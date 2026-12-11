#pragma once

#include "core/serial_transport.hpp"
#include "platform/ui_dispatcher.hpp"

#include <memory>

namespace ydi::win32 {

class SerialPort final : public ISerialTransport {
public:
    explicit SerialPort(UiDispatcher dispatch);
    ~SerialPort() override;

    bool open(std::string_view port, const SerialSettings& settings) override;
    void close() noexcept override;
    bool is_open() const noexcept override;
    bool can_read() const noexcept override { return is_open(); }
    bool can_write() const noexcept override { return is_open(); }
    std::ptrdiff_t write(ByteView bytes, WriteId id = 0) override;
    std::deque<ReceiveBatch> read_available() override;
    std::string error_message() const override { return error_; }

private:
    struct Connection;
    void stop() noexcept;
    friend struct SerialPortTestAccess;
    using PurgeRx = unsigned long (*)(void*);
    bool adopt(void* handle, PurgeRx purge);
    void post_event(Event event, std::uint64_t generation);
    void fail(unsigned long code);

    UiDispatcher dispatch_;
    std::unique_ptr<Connection> connection_;
    std::shared_ptr<std::uint64_t> generation_ = std::make_shared<std::uint64_t>();
    std::string error_;
};

}
