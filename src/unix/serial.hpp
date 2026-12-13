#pragma once
#include "core/tts_controller.hpp"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <sys/file.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

namespace ydi {
class Serial final : public ISerialTransport {
    friend struct SerialTestAccess;

    struct WriteRequest {
        WriteId id;
        Bytes bytes;
        std::size_t offset = 0;
    };

    static constexpr std::size_t ReceiveLimit = 64 * 1024;
    int fd = -1;
    WriteId last_write_id = 0;
    std::deque<WriteRequest> writes;
    std::deque<ReceiveBatch> received;
    std::size_t received_bytes = 0;
    bool failed = false;
    std::string error;

    static bool would_block(int code) { return code == EAGAIN || code == EWOULDBLOCK; }

    bool fail(std::string reason)
    {
        error = std::move(reason);
        received.clear();
        received_bytes = 0;
        failed = true;
        return false;
    }

    bool flush()
    {
        while (!writes.empty()) {
            // Drain input against the previous completed frame before every write attempt.
            if (!collect())
                return false;
            auto& request = writes.front();
            const auto n = ::write(fd, request.bytes.data() + request.offset,
                                   request.bytes.size() - request.offset);
            if (n < 0) {
                if (errno == EINTR) continue;
                if (would_block(errno)) return true;
                return fail(std::strerror(errno));
            }
            if (n == 0)
                return fail("串口已断开");
            request.offset += static_cast<std::size_t>(n);
            if (request.offset == request.bytes.size()) {
                last_write_id = request.id;
                writes.pop_front();
            }
        }
        return true;
    }

    bool collect()
    {
        if (failed)
            return false;
        char buffer[4096];
        while (true) {
            pollfd descriptor{fd, POLLIN, 0};
            if (::poll(&descriptor, 1, 0) < 0) {
                if (errno == EINTR) continue;
                return fail(std::strerror(errno));
            }
            if (!(descriptor.revents & POLLIN)) {
                if (descriptor.revents & (POLLERR | POLLHUP | POLLNVAL))
                    return fail("串口已断开");
                return true;
            }
            const auto n = ::read(fd, buffer, sizeof buffer);
            if (n < 0) {
                if (errno == EINTR) continue;
                if (would_block(errno) && !(descriptor.revents & (POLLERR | POLLHUP | POLLNVAL)))
                    return true;
                return fail(std::strerror(errno));
            }
            if (n == 0)
                return fail("串口已断开");
            const auto size = static_cast<std::size_t>(n);
            if (size > ReceiveLimit - received_bytes)
                return fail("串口接收缓冲区溢出（64 KiB），请重新连接。");
            if (received.empty() || received.back().after_write != last_write_id)
                received.push_back({last_write_id, {}});
            received.back().bytes.append(buffer, size);
            received_bytes += size;
        }
    }

public:
    static std::optional<std::vector<PortInfo>> enumerate(bool bluetooth,
                                                        const std::filesystem::path& directory = "/dev")
    {
        std::vector<PortInfo> ports;
        std::error_code ec;
        const std::filesystem::directory_iterator end;
        for (std::filesystem::directory_iterator entry(directory, ec); !ec && entry != end; entry.increment(ec)) {
            const auto name = entry->path().filename().string();
#ifdef __APPLE__
            if (!name.starts_with("cu.") || (!bluetooth && name.find("Bluetooth") != name.npos)) continue;
#else
            if (!name.starts_with("ttyUSB") && !name.starts_with("ttyACM") && !name.starts_with("ttyS")
                && !name.starts_with("ttyAMA") && !(bluetooth && name.starts_with("rfcomm"))) continue;
#endif
            PortInfo port{entry->path().string(), name};
            if (!port.valid()) continue;
            std::error_code status_error;
            if (entry->is_character_file(status_error))
                ports.push_back(std::move(port));
            else if (status_error && status_error != std::errc::no_such_file_or_directory)
                return std::nullopt;
        }
        if (ec) return std::nullopt;
        return ports;
    }

    ~Serial() override { close(); }
    bool open(std::string_view port, const SerialSettings& settings) override
    {
        close();
        if (settings != SerialSettings{}) return false;
        fd = ::open(std::string(port).c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
        termios config{};
        if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) == 0 && tcgetattr(fd, &config) == 0) {
            cfmakeraw(&config);
            config.c_cflag = CS8 | CLOCAL | CREAD;
            config.c_iflag = 0;
            config.c_cc[VMIN] = 1;
            config.c_cc[VTIME] = 0;
            if (!cfsetspeed(&config, B115200) && !tcsetattr(fd, TCSAFLUSH, &config)) {
                error.clear();
                return true;
            }
        }
        error = strerror(errno);
        close();
        return false;
    }
    void close() noexcept override
    {
        if (fd >= 0) ::close(std::exchange(fd, -1));
        last_write_id = 0;
        writes.clear();
        received.clear();
        received_bytes = 0;
        failed = false;
    }
    bool is_open() const noexcept override { return fd >= 0; }
    bool can_read() const noexcept override { return is_open(); }
    bool can_write() const noexcept override { return is_open(); }
    std::string error_message() const override { return error; }
    std::ptrdiff_t write(ByteView bytes, WriteId id) override
    {
        if (!is_open() || failed) return -1;
        if (!bytes.empty()) {
            writes.push_back({id, Bytes(bytes)});
            if (!flush()) return -1;
        }
        return static_cast<std::ptrdiff_t>(bytes.size());
    }
    std::deque<ReceiveBatch> read_available() override
    {
        if (is_open() && !collect()) return {};
        received_bytes = 0;
        return std::exchange(received, {});
    }
    void tick()
    {
        if (!is_open()) return;
        if (!flush() || !collect()) {
            close();
            notify(Event::Error);
        } else if (!received.empty()) notify(Event::Readable);
    }
};
}
