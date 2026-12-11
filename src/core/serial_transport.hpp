#pragma once

#include "core/tts_protocol.hpp"

#include <cstdint>
#include <functional>
#include <utility>

namespace ydi {

struct SerialSettings {
    int baud_rate = 115200;
    int data_bits = 8;
    int stop_bits = 1;
    enum class Parity { None } parity = Parity::None;
    enum class FlowControl { None } flow_control = FlowControl::None;
    bool operator==(const SerialSettings&) const = default;
};

// Deliver callbacks and expose buffered bytes on the controller's event loop.
// Posted notifications keep the handler captured when they were posted.
// Retire old I/O completions and their bytes when replacing a connection.
class ISerialTransport {
public:
    enum class Event { Readable, Closed, Error, Destroyed };
    using Handler = std::function<void(Event)>;

    virtual ~ISerialTransport()
    {
        if (auto handler = std::move(handler_))
            handler(Event::Destroyed);
    }

    virtual bool open(std::string_view port, const SerialSettings& settings) = 0;
    virtual void close() noexcept = 0;
    [[nodiscard]] virtual bool is_open() const noexcept = 0;
    [[nodiscard]] virtual bool can_read() const noexcept = 0;
    [[nodiscard]] virtual bool can_write() const noexcept = 0;
    // Return the byte count accepted for ordered delivery, or a negative value on failure.
    // A later write failure is reported through Event::Error.
    virtual std::ptrdiff_t write(ByteView bytes) = 0;
    // Drain all currently buffered receive bytes.
    virtual Bytes read_available() = 0;
    [[nodiscard]] virtual std::string error_message() const = 0;

    void set_event_handler(Handler handler) { handler_ = std::move(handler); }

protected:
    [[nodiscard]] Handler event_handler() const { return handler_; }
    void notify(Event event)
    {
        if (auto handler = event_handler())
            handler(event);
    }

private:
    Handler handler_;
};

using Milliseconds = std::int64_t;

class IScheduler {
public:
    using Task = std::function<void()>;
    using Ticket = std::uint64_t;
    virtual ~IScheduler() = default;
    [[nodiscard]] virtual Milliseconds now_ms() const noexcept = 0; // Monotonic clock.

    // One-shot callbacks run asynchronously, at or after the requested delay.
    // A callback already queued for delivery can run after cancellation.
    virtual Ticket schedule_after(Milliseconds delay, Task task) = 0;
    virtual void cancel(Ticket ticket) noexcept = 0;
};

}
