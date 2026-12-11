#include "platform/win32_scheduler.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <set>
#include <thread>

namespace ydi::win32 {
namespace {
using Clock = std::chrono::steady_clock;
}

struct Scheduler::State {
    using Deadline = std::pair<Clock::time_point, Ticket>;
    std::mutex mutex;
    std::condition_variable changed;
    std::set<Deadline> deadlines;
    std::map<Ticket, Task> tasks;
    Ticket next = 0;
    bool stopping = false;
    std::thread worker;
};

Scheduler::Scheduler(UiDispatcher dispatch) : state_(std::make_shared<State>())
{
    state_->worker = std::thread([state = state_.get(), weak = std::weak_ptr(state_),
                                  dispatch = std::move(dispatch)] {
        std::unique_lock lock(state->mutex);
        while (!state->stopping) {
            if (state->deadlines.empty()) {
                state->changed.wait(lock);
                continue;
            }
            const auto [due, id] = *state->deadlines.begin();
            if (due > Clock::now()) {
                state->changed.wait_until(lock, due);
                continue;
            }
            state->deadlines.erase(state->deadlines.begin());
            lock.unlock();
            dispatch([weak, id] {
                if (const auto current = weak.lock()) {
                    Task task;
                    {
                        const std::scoped_lock guard(current->mutex);
                        if (auto entry = current->tasks.extract(id))
                            task = std::move(entry.mapped());
                    }
                    if (task)
                        task();
                }
            });
            lock.lock();
        }
    });
}

Scheduler::~Scheduler()
{
    {
        const std::scoped_lock lock(state_->mutex);
        state_->stopping = true;
    }
    state_->changed.notify_one();
    state_->worker.join();
}

Milliseconds Scheduler::now_ms() const noexcept
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

IScheduler::Ticket Scheduler::schedule_after(Milliseconds delay, Task task)
{
    const auto now = Clock::now();
    const auto limit = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::time_point::max() - now);
    const auto due = now + std::chrono::milliseconds(std::clamp(delay, Milliseconds{0}, limit.count()));
    const std::scoped_lock lock(state_->mutex);
    const auto id = ++state_->next;
    state_->tasks.emplace(id, std::move(task));
    try {
        state_->deadlines.emplace(due, id);
    } catch (...) {
        state_->tasks.erase(id);
        throw;
    }
    state_->changed.notify_one();
    return id;
}

void Scheduler::cancel(Ticket ticket) noexcept
{
    const std::scoped_lock lock(state_->mutex);
    state_->tasks.erase(ticket);
    const auto it = std::ranges::find(state_->deadlines, ticket, &State::Deadline::second);
    if (it != state_->deadlines.end())
        state_->deadlines.erase(it);
    state_->changed.notify_one();
}

}
