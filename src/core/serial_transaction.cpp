#include "core/serial_transaction.hpp"

#include <algorithm>
#include <ranges>

namespace ydi {

SerialTransaction::SerialTransaction(const std::shared_ptr<ISerialTransport>& transport,
                                     IScheduler& scheduler, FrameLog* log, Callbacks callbacks)
    : transport_(transport), scheduler_(scheduler), log_(log), callbacks_(std::move(callbacks))
{
    bind_events();
}

SerialTransaction::~SerialTransaction()
{
    lifetime_.reset();
    stop_timer();
    if (auto transport = transport_.lock())
        transport->set_event_handler({});
}

void SerialTransaction::renew_connection()
{
    ++connection_generation_;
    bind_events();
}

void SerialTransaction::bind_events()
{
    if (auto transport = transport_.lock()) {
        const auto receive_generation = ++receive_generation_;
        transport->set_event_handler([this, life = std::weak_ptr(lifetime_), connection = connection_generation_,
                                      receive_generation](ISerialTransport::Event event) {
            if (life.expired() || connection != connection_generation_)
                return;
            if (event != ISerialTransport::Event::Readable || receive_generation == receive_generation_)
                on_event(event);
        });
    }
}

bool SerialTransaction::start(std::vector<Step> steps, std::optional<int> timeout_ms)
{
    const auto transport = transport_.lock();
    if (busy() || steps.empty() || !transport || !transport->is_open() || !transport->can_read()
        || !transport->can_write() || std::ranges::any_of(steps, [](const Step& step) { return step.frame.empty(); }))
        return false;

    ++generation_;
    phase_ = Phase::Ready;
    index_ = 0;
    timeout_ms_ = timeout_ms;
    steps_ = std::move(steps);
    response_.clear();
    received_.clear();
    write_next();
    return true;
}

void SerialTransaction::write_next()
{
    if (index_ == steps_.size()) {
        finish(true);
        return;
    }
    const auto transport = transport_.lock();
    if (!transport || !transport->is_open()) {
        finish(false, "串口连接已断开，请重新打开。");
        return;
    }

    if (last_activity_ms_) {
        const auto elapsed = scheduler_.now_ms() - *last_activity_ms_;
        if (elapsed < FrameGapMs) {
            arm_timer(static_cast<int>(FrameGapMs - elapsed), [this] { write_next(); });
            return;
        }
    }

    const auto generation = generation_;
    const auto step = steps_[index_];
    const std::weak_ptr life = lifetime_;
    if (const auto progress = callbacks_.progress)
        progress(step.description, index_ + 1, steps_.size());
    if (life.expired() || generation_ != generation)
        return;

    bind_events();
    on_event(ISerialTransport::Event::Readable);
    if (life.expired() || generation_ != generation)
        return;

    const auto reply_timeout = step.reply == Reply::Configuration ? ReadConfigurationTimeoutMs : NormalTimeoutMs;
    const auto timeout = step.timeout_ms > 0 ? step.timeout_ms : std::max(1, timeout_ms_.value_or(reply_timeout));
    phase_ = Phase::Writing;
    last_activity_ms_ = scheduler_.now_ms();
    if (log_)
        log_->record(*last_activity_ms_, FrameDirection::Tx, step.frame);
    const auto written = transport->write(step.frame, ++write_id_);
    if (life.expired() || generation_ != generation)
        return;
    if (written != static_cast<std::ptrdiff_t>(step.frame.size())) {
        finish(false, "写入失败：" + transport->error_message());
        return;
    }

    phase_ = Phase::Waiting;
    const auto elapsed = scheduler_.now_ms() - *last_activity_ms_;
    arm_timer(static_cast<int>(std::max<Milliseconds>(0, timeout - elapsed)), [this] {
        const auto& current = steps_[index_];
        if (current.reply == Reply::SpeechAcknowledgement)
            finish(false, "等待播报确认超时：模块可能仍在合成，请稍候勿重复发送。");
        else
            finish(false, current.description + "超时，请检查模块供电与接线后重新连接。");
    });
    consume_reply();
    if (life.expired() || generation_ != generation || phase_ != Phase::Waiting)
        return;
    if (const auto waiting = callbacks_.waiting)
        waiting(index_ + 1, steps_.size(), timeout);
}

void SerialTransaction::on_event(ISerialTransport::Event event)
{
    const auto transport = transport_.lock();
    if (event != ISerialTransport::Event::Readable) {
        const auto reason = event == ISerialTransport::Event::Destroyed
            ? "串口连接已释放，当前操作已取消。"
            : (event == ISerialTransport::Event::Error && transport
                  ? transport->error_message() : "串口连接已断开，请重新打开。");
        if (const auto transport_lost = callbacks_.transport_lost)
            transport_lost(reason);
        else
            cancel(reason);
        return;
    }

    if (!transport)
        return;
    const std::weak_ptr life = lifetime_;
    const auto generation = generation_;
    const auto batches = transport->read_available();
    if (life.expired() || generation_ != generation)
        return;
    for (const auto& batch : batches) {
        if (log_)
            log_->record(scheduler_.now_ms(), FrameDirection::Rx, batch.bytes);
        if (batch.after_write == write_id_ && (phase_ == Phase::Writing || phase_ == Phase::Waiting))
            received_ += batch.bytes;
    }
    if (phase_ == Phase::Waiting)
        consume_reply();
}

void SerialTransaction::consume_reply()
{
    const auto& step = steps_[index_];
    std::size_t offset = 0;
    while (offset < received_.size()) {
        const auto code = received_[offset];
        if (code == '\x5f' || code == '\x5e') {
            const std::size_t packet_size = code == '\x5f' ? 18 : 13;
            if (received_.size() - offset < packet_size)
                break;
            if (code == '\x5f' && step.reply == Reply::Configuration) {
                const auto packet = ByteView(received_).substr(offset, packet_size);
                if (!parse_configuration(packet)) {
                    finish(false, "读取配置失败：模块返回参数超出有效范围。");
                    return;
                }
                response_ = packet;
                accept_reply();
                return;
            }
            offset += packet_size;
            continue;
        }

        ++offset;
        if (code == '\x45') {
            finish(false, step.description + "失败：模块拒绝了命令。");
            return;
        }
        if (code == '\x4f' && step.reply != Reply::Configuration) {
            accept_reply();
            return;
        }
    }
    received_.erase(0, offset);
}

void SerialTransaction::accept_reply()
{
    phase_ = Phase::Pacing;
    received_.clear();
    last_activity_ms_ = scheduler_.now_ms();
    arm_timer(FrameGapMs, [this] {
        ++index_;
        phase_ = Phase::Ready;
        write_next();
    });
    if (const auto module_response = callbacks_.module_response)
        module_response(*last_activity_ms_);
}

void SerialTransaction::cancel(std::string reason)
{
    finish(false, std::move(reason));
}

void SerialTransaction::finish(bool success, std::string message)
{
    if (!busy())
        return;
    stop_timer();
    phase_ = Phase::Idle;
    ++generation_;
    bind_events();
    steps_.clear();
    received_.clear();
    if (!success)
        response_.clear();
    if (const auto finished = callbacks_.finished)
        finished(success, std::move(message));
}

void SerialTransaction::arm_timer(int delay, IScheduler::Task task)
{
    stop_timer();
    timer_ = scheduler_.schedule_after(delay, [this, life = std::weak_ptr(lifetime_), generation = generation_,
                                              timer_generation = timer_generation_, task = std::move(task)] {
        if (life.expired() || generation != generation_ || timer_generation != timer_generation_)
            return;
        timer_.reset();
        task();
    });
}

void SerialTransaction::stop_timer()
{
    ++timer_generation_;
    if (timer_) {
        scheduler_.cancel(*timer_);
        timer_.reset();
    }
}

}
