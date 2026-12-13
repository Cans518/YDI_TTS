#include "platform/posix_serial_port.hpp"

#include <doctest/doctest.h>

#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace ydi::posix {
struct SerialTestAccess {
    static bool adopt(SerialPort& port, int fd) { return port.adopt(fd); }
};
}

namespace {

using Event = ydi::ISerialTransport::Event;

class EventLoop {
public:
    ydi::UiDispatcher dispatcher()
    {
        return [this](auto task) {
            {
                std::scoped_lock lock(mutex_);
                tasks_.push_back(std::move(task));
            }
            ready_.notify_one();
        };
    }

    std::function<void()> next()
    {
        std::unique_lock lock(mutex_);
        REQUIRE(ready_.wait_for(lock, std::chrono::seconds(2), [&] { return !tasks_.empty(); }));
        auto task = std::move(tasks_.front());
        tasks_.pop_front();
        return task;
    }

private:
    std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<std::function<void()>> tasks_;
};

struct SocketPair {
    EventLoop loop;
    ydi::posix::SerialPort port{loop.dispatcher()};
    int peer = -1;

    SocketPair()
    {
        int sockets[2];
        REQUIRE(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
        peer = sockets[1];
        REQUIRE(fcntl(sockets[0], F_SETFL, O_NONBLOCK) == 0);
        const int capacity = 4096;
        REQUIRE(setsockopt(sockets[0], SOL_SOCKET, SO_SNDBUF, &capacity, sizeof capacity) == 0);
        REQUIRE(ydi::posix::SerialTestAccess::adopt(port, sockets[0]));
    }

    ~SocketPair()
    {
        port.close();
        close(peer);
    }
};

ssize_t read_peer(int peer, char* buffer, std::size_t capacity)
{
    pollfd fd{peer, POLLIN, 0};
    REQUIRE(poll(&fd, 1, 2000) == 1);
    return read(peer, buffer, capacity);
}

}

TEST_CASE("POSIX close discards queued UI notifications from a retired descriptor" * doctest::test_suite("platform"))
{
    std::vector<Event> events;
    SocketPair pair;
    pair.port.set_event_handler([&](auto event) { events.push_back(event); });
    REQUIRE(write(pair.peer, "stale", 5) == 5);
    auto queued = pair.loop.next();
    pair.port.close();
    queued();
    CHECK(events.empty());
    CHECK_FALSE(pair.port.is_open());
    CHECK(pair.port.read_available().empty());
    pair.port.set_event_handler({});
}

TEST_CASE("POSIX serial preserves binary bytes and write IDs" * doctest::test_suite("platform"))
{
    const int master = posix_openpt(O_RDWR | O_NOCTTY);
    REQUIRE(master >= 0);
    REQUIRE(grantpt(master) == 0);
    REQUIRE(unlockpt(master) == 0);
    auto name = ptsname(master);
    REQUIRE(name != nullptr);
    EventLoop loop;
    ydi::posix::SerialPort port(loop.dispatcher());
    REQUIRE(port.open(name, {}));
    ydi::posix::SerialPort competing(loop.dispatcher());
    CHECK_FALSE(competing.open(name, {}));
    const auto frame = ydi::status_query_frame();
    REQUIRE(port.write(frame, 17) == 4);
    char data[4];
    REQUIRE(read_peer(master, data, sizeof data) == 4);
    CHECK(std::string(data, 4) == frame);
    bool notified = false;
    port.set_event_handler([&](auto event) { notified = event == Event::Readable; });
    REQUIRE(write(master, "\x41", 1) == 1);
    loop.next()();
    port.set_event_handler({});
    REQUIRE(notified);
    auto batches = port.read_available();
    REQUIRE(batches.size() == 1);
    CHECK(batches.front().after_write == 17);
    CHECK(batches.front().bytes == "A");
    port.close();
    CHECK(port.write(frame, 18) < 0);
    CHECK(port.read_available().empty());
    REQUIRE(competing.open(name, {}));
    competing.close();
    close(master);
}

TEST_CASE("POSIX serial keeps old receive IDs through partial and queued writes" * doctest::test_suite("platform"))
{
    SocketPair pair;
    auto& port = pair.port;
    char buffer[8192];
    REQUIRE(port.write("first", 7) == 5);
    REQUIRE(read_peer(pair.peer, buffer, sizeof buffer) == 5);
    REQUIRE(write(pair.peer, "before", 6) == 6);

    const ydi::Bytes frame(1024 * 1024, 'A');
    REQUIRE(port.write(frame, 8) == static_cast<std::ptrdiff_t>(frame.size()));
    REQUIRE(port.write("second", 9) == 6);
    REQUIRE(write(pair.peer, "during", 6) == 6);
    pair.loop.next()();
    auto batches = port.read_available();
    REQUIRE(batches.size() == 1);
    if (batches.front().bytes == "before") {
        pair.loop.next()();
        const auto during = port.read_available();
        REQUIRE(during.size() == 1);
        CHECK(during.front().after_write == 7);
        batches.front().bytes += during.front().bytes;
    }
    CHECK(batches[0].after_write == 7);
    CHECK(batches[0].bytes == "beforeduring");

    const auto first_chunk = read_peer(pair.peer, buffer, sizeof buffer);
    REQUIRE(first_chunk > 0);
    REQUIRE(static_cast<std::size_t>(first_chunk) < frame.size());
    ydi::Bytes submitted(buffer, static_cast<std::size_t>(first_chunk));
    while (submitted.size() < frame.size() + 6) {
        const auto size = read_peer(pair.peer, buffer, sizeof buffer);
        REQUIRE(size > 0);
        submitted.append(buffer, static_cast<std::size_t>(size));
    }
    CHECK(submitted == frame + "second");
    REQUIRE(write(pair.peer, "reply", 5) == 5);
    pair.loop.next()();
    batches = port.read_available();
    REQUIRE(batches.size() == 1);
    CHECK(batches[0].after_write == 9);
    CHECK(batches[0].bytes == "reply");
}

TEST_CASE("POSIX serial reports EOF and limits buffered input to 64 KiB" * doctest::test_suite("platform"))
{
    std::vector<Event> events;
    SocketPair pair;
    pair.port.set_event_handler([&](Event event) { events.push_back(event); });
    SUBCASE("read returns zero on peer shutdown")
    {
        REQUIRE(shutdown(pair.peer, SHUT_WR) == 0);
        pair.loop.next()();
        CHECK(pair.port.error_message() == "串口已断开");
        CHECK(events == std::vector{Event::Error});
    }
    SUBCASE("the byte after 64 KiB closes the connection and clears the queue")
    {
        const ydi::Bytes data(4096, 'X');
        REQUIRE(write(pair.peer, data.data(), data.size()) == static_cast<std::ptrdiff_t>(data.size()));
        pair.loop.next()();
        CHECK(events == std::vector{Event::Readable});
        events.clear();
        for (int i = 1; i < 16; ++i)
            REQUIRE(write(pair.peer, data.data(), data.size()) == static_cast<std::ptrdiff_t>(data.size()));
        REQUIRE(pair.port.is_open());
        REQUIRE(write(pair.peer, "X", 1) == 1);
        pair.loop.next()();
        CHECK(pair.port.error_message().contains("64 KiB"));
        CHECK(events == std::vector{Event::Error});
    }
    CHECK_FALSE(pair.port.is_open());
    CHECK(pair.port.read_available().empty());
    pair.port.set_event_handler({});
}

TEST_CASE("POSIX enumeration distinguishes a failed scan and skips invalid UTF-8" * doctest::test_suite("platform"))
{
    struct Directory {
        char path[sizeof "/tmp/ydi-ports-XXXXXX"] = "/tmp/ydi-ports-XXXXXX";
        Directory() { REQUIRE(mkdtemp(path) != nullptr); }
        ~Directory()
        {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
        }
    } directory;
    const std::filesystem::path root(directory.path);
    CHECK_FALSE(ydi::posix::enumerate_serial_ports(false, root / "missing"));
    const auto empty = ydi::posix::enumerate_serial_ports(false, root);
    REQUIRE(empty);
    CHECK(empty->empty());
#ifdef __APPLE__
    const std::string name = "cu.test";
#else
    const std::string name = "ttyUSBtest";
#endif
    REQUIRE(symlink("/dev/null", (root / name).c_str()) == 0);
#ifndef __APPLE__
    // Filesystems used by macOS may reject invalid UTF-8 names at creation.
    REQUIRE(symlink("/dev/null", (root / (name + "\xff")).c_str()) == 0);
#endif
    const auto ports = ydi::posix::enumerate_serial_ports(false, root);
    REQUIRE(ports);
    CHECK((*ports == std::vector<ydi::PortInfo>{{(root / name).string(), name}}));
}

TEST_CASE("POSIX GBK converter can reopen after rejecting unsupported input" * doctest::test_suite("platform"))
{
    for (int attempt = 0; attempt < 16; ++attempt) {
        CHECK(ydi::encode_text("😀").error == ydi::TextError::Unsupported);
        const auto text = ydi::encode_text("中文");
        REQUIRE(text.valid());
        CHECK(text.bytes == "\xd6\xd0\xce\xc4");
    }
}
