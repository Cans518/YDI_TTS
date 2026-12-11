#pragma once

#include "core/tts_controller.hpp"

#include <memory>

namespace ydi::app {

class MockTransport final : public ISerialTransport {
public:
    explicit MockTransport(IScheduler& scheduler);
    ~MockTransport() override;

    [[nodiscard]] static std::vector<PortInfo> enumerate_ports(bool include_bluetooth = false);

    bool open(std::string_view port, const SerialSettings&) override;
    void close() noexcept override;
    bool is_open() const noexcept override { return port_.has_value(); }
    bool can_read() const noexcept override { return is_open(); }
    bool can_write() const noexcept override { return is_open(); }
    std::ptrdiff_t write(ByteView frame, WriteId id = 0) override;
    std::deque<ReceiveBatch> read_available() override { return std::exchange(received_, {}); }
    std::string error_message() const override { return "虚拟串口不可用或未连接"; }

private:
    struct Device;
    struct PendingReply {
        Milliseconds delay;
        ReceiveBatch batch;
        Handler handler;
    };

    void schedule_reply();

    IScheduler& scheduler_;
    std::vector<Device> devices_;
    std::optional<std::size_t> port_;
    std::shared_ptr<int> connection_;
    std::optional<IScheduler::Ticket> timer_;
    std::deque<PendingReply> pending_;
    std::deque<ReceiveBatch> received_;
};

}
