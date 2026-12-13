#pragma once

#include "core/tts_controller.hpp"
#include "platform/ui_dispatcher.hpp"

namespace ydi::posix {

[[nodiscard]] std::optional<std::vector<PortInfo>> enumerate_serial_ports(
    bool include_bluetooth, const std::filesystem::path& directory = "/dev");

class SerialPort final : public ISerialTransport {
public:
    explicit SerialPort(UiDispatcher dispatch);
    ~SerialPort() override;

    bool open(std::string_view port, const SerialSettings& settings) override;
    void close() noexcept override;
    [[nodiscard]] bool is_open() const noexcept override;
    [[nodiscard]] bool can_read() const noexcept override { return is_open(); }
    [[nodiscard]] bool can_write() const noexcept override { return is_open(); }
    [[nodiscard]] std::string error_message() const override;
    std::ptrdiff_t write(ByteView bytes, WriteId id = 0) override;
    std::deque<ReceiveBatch> read_available() override;

private:
    friend struct SerialTestAccess;
    struct Connection;
    bool adopt(int descriptor);
    void stop() noexcept;

    UiDispatcher dispatch_;
    std::unique_ptr<Connection> connection_;
    std::shared_ptr<std::uint64_t> generation_ = std::make_shared<std::uint64_t>(0);
    std::string error_;
};

}
