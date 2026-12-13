#pragma once
#include "core/tts_controller.hpp"
#include <algorithm>
#include <filesystem>
#include <cstring>
#include <fcntl.h>
#include <sys/file.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

namespace ydi {
class Serial final : public ISerialTransport {
    int fd = -1;
    WriteId last = 0;
    Bytes pending;
    std::deque<ReceiveBatch> received;
    std::string error;

    bool flush()
    {
        while (!pending.empty()) {
            auto n = ::write(fd, pending.data(), pending.size());
            if (n < 0 && errno == EINTR) continue;
            if (n < 0 && errno == EAGAIN) break;
            if (n <= 0) {
                error = strerror(errno);
                return false;
            }
            pending.erase(0, n);
        }
        return true;
    }

    bool collect()
    {
        char buffer[4096];
        for (int i = 0; i < 16; ++i) {
            auto n = ::read(fd, buffer, sizeof buffer);
            if (n == 0 || (n < 0 && errno == EAGAIN)) break;
            if (n < 0 && errno == EINTR) continue;
            if (n < 0) {
                error = strerror(errno);
                return false;
            }
            received.push_back({last, Bytes(buffer, n)});
        }
        return true;
    }

public:
    static std::vector<PortInfo> enumerate(bool bluetooth)
    {
        std::vector<PortInfo> ports;
        std::error_code ec;
        for (auto& entry : std::filesystem::directory_iterator("/dev", ec)) {
            auto name = entry.path().filename().string();
#ifdef __APPLE__
            if (!name.starts_with("cu.") || (!bluetooth && name.find("Bluetooth") != name.npos)) continue;
#else
            if (!name.starts_with("ttyUSB") && !name.starts_with("ttyACM") && !name.starts_with("ttyS")
                && !name.starts_with("ttyAMA") && !(bluetooth && name.starts_with("rfcomm"))) continue;
#endif
            if (entry.is_character_file(ec)) ports.push_back({entry.path().string(), name});
        }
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
        last = 0;
        pending.clear();
        received.clear();
    }
    bool is_open() const noexcept override { return fd >= 0; }
    bool can_read() const noexcept override { return is_open(); }
    bool can_write() const noexcept override { return is_open(); }
    std::string error_message() const override { return error; }
    std::ptrdiff_t write(ByteView bytes, WriteId id) override
    {
        if (!is_open() || !collect()) return -1;
        pending.append(bytes);
        last = id;
        if (!flush()) return -1;
        return bytes.size();
    }
    std::deque<ReceiveBatch> read_available() override
    {
        if (is_open()) collect();
        return std::exchange(received, {});
    }
    void tick()
    {
        if (!is_open()) return;
        pollfd p{fd, POLLIN, 0};
        if (::poll(&p, 1, 0) < 0) {
            if (errno == EINTR) return;
            error = strerror(errno);
            notify(Event::Error);
            return;
        }
        if ((p.revents & (POLLERR | POLLHUP | POLLNVAL)) || !flush() || !collect()) {
            if (error.empty()) error = "串口已断开";
            notify(Event::Error);
        } else if (!received.empty()) notify(Event::Readable);
    }
};
}
