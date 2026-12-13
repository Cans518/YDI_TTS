#include "unix/serial.hpp"
#include <doctest/doctest.h>
#include <cstdlib>
#include <sys/socket.h>

namespace ydi {
struct SerialTestAccess {
    static void adopt(Serial& port, int fd) { port.descriptor_ = fd; }
};
}

namespace {

struct SocketPair {
    ydi::Serial port;
    int peer = -1;

    SocketPair()
    {
        int sockets[2];
        REQUIRE(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
        ydi::SerialTestAccess::adopt(port, sockets[0]);
        peer = sockets[1];
        REQUIRE(fcntl(sockets[0], F_SETFL, O_NONBLOCK) == 0);
        REQUIRE(fcntl(peer, F_SETFL, O_NONBLOCK) == 0);
        const int capacity = 4096;
        REQUIRE(setsockopt(sockets[0], SOL_SOCKET, SO_SNDBUF, &capacity, sizeof capacity) == 0);
    }
    ~SocketPair() { close(peer); }
};

}

TEST_CASE("POSIX reports a watch registration failure and closes the descriptor" * doctest::test_suite("platform"))
{
    using Event = ydi::ISerialTransport::Event;
    SocketPair pair;
    std::vector<Event> events;
    pair.port.set_event_handler([&](Event event) {
        events.push_back(event);
        CHECK_FALSE(pair.port.is_open());
        CHECK(pair.port.error_message() == "watch failed");
    });
    pair.port.report_error("watch failed");
    pair.port.report_error("watch failed again");
    CHECK(events == std::vector{Event::Error});
    CHECK(pair.port.fd() == -1);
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
    ydi::Serial port;
    REQUIRE(port.open(name, {}));
    ydi::Serial competing;
    CHECK_FALSE(competing.open(name, {}));
    const auto frame = ydi::status_query_frame();
    REQUIRE(port.write(frame, 17) == 4);
    pollfd fd{master, POLLIN, 0};
    REQUIRE(poll(&fd, 1, 1000) == 1);
    char data[4];
    REQUIRE(read(master, data, sizeof data) == 4);
    CHECK(std::string(data, 4) == frame);
    REQUIRE(write(master, "\x41", 1) == 1);
    bool notified = false;
    port.set_event_handler([&](auto e) { notified = e == ydi::ISerialTransport::Event::Readable; });
    for (int i = 0; !notified && i < 100; ++i) {
        usleep(1000);
        port.tick();
    }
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
    REQUIRE(read(pair.peer, buffer, sizeof buffer) == 5);
    REQUIRE(write(pair.peer, "before", 6) == 6);

    const ydi::Bytes frame(1024 * 1024, 'A');
    REQUIRE(port.write(frame, 8) == static_cast<std::ptrdiff_t>(frame.size()));
    REQUIRE(port.write("second", 9) == 6);
    CHECK(port.fd() >= 0);
    CHECK(port.wants_write());
    REQUIRE(write(pair.peer, "during", 6) == 6);
    port.tick();
    auto batches = port.read_available();
    REQUIRE(batches.size() == 1);
    CHECK(batches[0].after_write == 7);
    CHECK(batches[0].bytes == "beforeduring");

    const auto first_chunk = read(pair.peer, buffer, sizeof buffer);
    REQUIRE(first_chunk > 0);
    REQUIRE(static_cast<std::size_t>(first_chunk) < frame.size());
    ydi::Bytes submitted(buffer, static_cast<std::size_t>(first_chunk));
    while (submitted.size() < frame.size() + 6) {
        port.tick();
        const auto size = read(pair.peer, buffer, sizeof buffer);
        REQUIRE(size > 0);
        submitted.append(buffer, static_cast<std::size_t>(size));
    }
    CHECK(submitted == frame + "second");
    CHECK_FALSE(port.wants_write());
    REQUIRE(write(pair.peer, "reply", 5) == 5);
    batches = port.read_available();
    REQUIRE(batches.size() == 1);
    CHECK(batches[0].after_write == 9);
    CHECK(batches[0].bytes == "reply");
}

TEST_CASE("POSIX serial reports EOF and limits buffered input to 64 KiB" * doctest::test_suite("platform"))
{
    using Event = ydi::ISerialTransport::Event;
    std::vector<Event> events;
    SocketPair pair;
    pair.port.set_event_handler([&](Event event) { events.push_back(event); });
    SUBCASE("read returns zero on peer shutdown")
    {
        REQUIRE(shutdown(pair.peer, SHUT_WR) == 0);
        pair.port.tick();
        CHECK(pair.port.error_message() == "串口已断开");
    }
    SUBCASE("the byte after 64 KiB closes the connection and clears the queue")
    {
        const ydi::Bytes data(4096, 'X');
        for (int i = 0; i < 16; ++i) {
            REQUIRE(write(pair.peer, data.data(), data.size()) == static_cast<std::ptrdiff_t>(data.size()));
            pair.port.tick();
        }
        REQUIRE(pair.port.is_open());
        REQUIRE(events.size() == 16);
        CHECK(std::ranges::all_of(events, [](Event event) { return event == Event::Readable; }));
        events.clear();
        REQUIRE(write(pair.peer, "X", 1) == 1);
        pair.port.tick();
        CHECK(pair.port.error_message().contains("64 KiB"));
    }
    pair.port.tick();
    CHECK(events == std::vector{Event::Error});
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
    CHECK_FALSE(ydi::Serial::enumerate(false, root / "missing"));
    const auto empty = ydi::Serial::enumerate(false, root);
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
    const auto ports = ydi::Serial::enumerate(false, root);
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
