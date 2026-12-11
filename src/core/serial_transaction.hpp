#pragma once

#include "core/frame_log.hpp"

#include <memory>
#include <vector>

namespace ydi {

class SerialTransaction {
public:
    enum class Reply { Acknowledgement, SpeechAcknowledgement, Configuration };
    struct Step {
        Bytes frame;
        std::string description;
        Reply reply = Reply::Acknowledgement;
        int timeout_ms = 0;
    };

    struct Callbacks {
        std::function<void(std::string_view, std::size_t, std::size_t)> progress;
        std::function<void(std::size_t, std::size_t, int)> waiting;
        std::function<void(Milliseconds)> module_response;
        std::function<void(bool, std::string)> finished;
        std::function<void(std::string)> transport_lost;
    };

    SerialTransaction(const std::shared_ptr<ISerialTransport>& transport, IScheduler& scheduler,
                      FrameLog* log = nullptr, Callbacks callbacks = {});
    ~SerialTransaction();
    SerialTransaction(const SerialTransaction&) = delete;
    SerialTransaction& operator=(const SerialTransaction&) = delete;

    bool start(std::vector<Step> steps, std::optional<int> timeout_ms = {});
    void cancel(std::string reason = "连接已断开，操作已取消。");

    // Call when closing or opening a connection to invalidate posted notifications.
    void renew_connection();
    [[nodiscard]] bool busy() const { return phase_ != Phase::Idle; }
    [[nodiscard]] const Bytes& response() const { return response_; }

private:
    enum class Phase { Idle, Ready, Writing, Waiting, Pacing };

    void bind_events();
    void on_event(ISerialTransport::Event event);
    void write_next();
    void consume_reply();
    void accept_reply();
    void finish(bool success, std::string message = {});
    void arm_timer(int delay, IScheduler::Task task);
    void stop_timer();

    std::weak_ptr<ISerialTransport> transport_;
    IScheduler& scheduler_;
    FrameLog* log_;
    Callbacks callbacks_;
    std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
    std::vector<Step> steps_;
    Bytes received_;
    Bytes response_;
    std::size_t index_ = 0;
    std::optional<int> timeout_ms_;
    Phase phase_ = Phase::Idle;
    std::optional<IScheduler::Ticket> timer_;
    std::optional<Milliseconds> last_activity_ms_;
    std::uint64_t generation_ = 0;
    std::uint64_t connection_generation_ = 0;
    std::uint64_t receive_generation_ = 0;
    ISerialTransport::WriteId write_id_ = 0;
    std::uint64_t timer_generation_ = 0;
};

}
