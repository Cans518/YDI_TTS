#pragma once

#include "core/serial_transport.hpp"

#include <optional>
#include <vector>

namespace test {

class MemoryTransport final : public ydi::ISerialTransport {
public:
    bool fail_open = false;
    bool readable = true;
    bool writable = true;
    bool reject_writes = false;
    std::string error = "模拟端口被占用";
    std::string opened_port;
    ydi::SerialSettings settings;
    std::optional<std::ptrdiff_t> accepted_bytes;
    std::vector<ydi::Bytes> writes;
    std::function<void(ydi::ByteView)> on_write;
    int open_attempts = 0;
    int close_count = 0;

    bool open(std::string_view port = "COM1", const ydi::SerialSettings& requested = {}) override
    {
        ++open_attempts;
        opened_port = port;
        settings = requested;
        return open_ = !fail_open;
    }

    void close() noexcept override
    {
        ++close_count;
        open_ = false;
        notify(Event::Closed);
    }

    [[nodiscard]] bool is_open() const noexcept override { return open_; }
    [[nodiscard]] bool can_read() const noexcept override { return readable; }
    [[nodiscard]] bool can_write() const noexcept override { return writable; }
    [[nodiscard]] std::string error_message() const override { return error; }

    std::ptrdiff_t write(ydi::ByteView frame) override
    {
        if (reject_writes)
            return -1;
        writes.emplace_back(frame);
        if (on_write)
            on_write(frame);
        return accepted_bytes.value_or(static_cast<std::ptrdiff_t>(frame.size()));
    }

    ydi::Bytes read_available() override { return std::exchange(rx_, {}); }
    void buffer(ydi::ByteView bytes) { rx_.append(bytes); }
    void feed(ydi::ByteView bytes)
    {
        buffer(bytes);
        notify(Event::Readable);
    }

    [[nodiscard]] Handler capture_handler() const { return event_handler(); }

    void unplug()
    {
        error = "模拟拔出";
        notify(Event::Error);
    }

private:
    bool open_ = false;
    ydi::Bytes rx_;
};

}
