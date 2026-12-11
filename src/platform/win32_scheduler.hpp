#pragma once

#include "core/serial_transport.hpp"
#include "platform/ui_dispatcher.hpp"

#include <memory>

namespace ydi::win32 {

class Scheduler final : public IScheduler {
public:
    explicit Scheduler(UiDispatcher dispatch);
    ~Scheduler() override;

    [[nodiscard]] Milliseconds now_ms() const noexcept override;
    Ticket schedule_after(Milliseconds delay, Task task) override;
    void cancel(Ticket ticket) noexcept override;

private:
    struct State;
    std::shared_ptr<State> state_;
};

}
