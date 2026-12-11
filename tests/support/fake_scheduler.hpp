#pragma once

#include "core/serial_transport.hpp"

#include <chrono>
#include <map>
#include <thread>

namespace test {

class FakeScheduler final : public ydi::IScheduler {
public:
    [[nodiscard]] ydi::Milliseconds now_ms() const noexcept override { return now_; }

    Ticket schedule_after(ydi::Milliseconds delay, Task task) override
    {
        tasks_.emplace(std::pair{now_ + delay, ++last_ticket_}, std::move(task));
        return last_ticket_;
    }

    // Simulate callbacks that were queued for delivery before they were cancelled.
    void cancel(Ticket) noexcept override {}

    void advance(ydi::Milliseconds duration)
    {
        const auto target = now_ + duration;
        while (!tasks_.empty() && tasks_.begin()->first.first <= target) {
            auto next = tasks_.extract(tasks_.begin());
            now_ = next.key().first;
            next.mapped()();
        }
        now_ = target;
    }

private:
    ydi::Milliseconds now_ = 0;
    Ticket last_ticket_ = 0;
    std::map<std::pair<ydi::Milliseconds, Ticket>, Task> tasks_;
};

class RealScheduler final : public ydi::IScheduler {
public:
    [[nodiscard]] ydi::Milliseconds now_ms() const noexcept override
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - origin_).count();
    }

    Ticket schedule_after(ydi::Milliseconds delay, Task task) override
    {
        const auto deadline = Clock::now() + std::chrono::milliseconds(delay);
        tasks_.emplace(std::pair{deadline, ++last_ticket_}, std::move(task));
        return last_ticket_;
    }

    void cancel(Ticket ticket) noexcept override
    {
        std::erase_if(tasks_, [ticket](const auto& entry) { return entry.first.second == ticket; });
    }

    bool run_next()
    {
        if (tasks_.empty())
            return false;
        auto next = tasks_.extract(tasks_.begin());
        std::this_thread::sleep_until(next.key().first);
        next.mapped()();
        return true;
    }

private:
    using Clock = std::chrono::steady_clock;
    const Clock::time_point origin_ = Clock::now();
    Ticket last_ticket_ = 0;
    std::map<std::pair<Clock::time_point, Ticket>, Task> tasks_;
};

}
