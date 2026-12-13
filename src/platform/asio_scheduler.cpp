#include "platform/asio_scheduler.hpp"

#include <asio/io_context.hpp>
#include <asio/steady_timer.hpp>
#include <asio/strand.hpp>

#include <algorithm>
#include <map>
#include <mutex>
#include <thread>

namespace ydi {
namespace {
using Clock = std::chrono::steady_clock;
}

struct AsioScheduler::State {
    struct Entry {
        asio::steady_timer timer;
        Task task;
    };

    asio::io_context context;
    asio::strand<asio::io_context::executor_type> strand{context.get_executor()};
    asio::executor_work_guard<asio::io_context::executor_type> work{context.get_executor()};
    UiDispatcher dispatch;
    std::mutex mutex;
    std::map<Ticket, Entry> tasks;
    Ticket next = 0;
    std::thread worker;
};

AsioScheduler::AsioScheduler(UiDispatcher dispatch) : state_(std::make_shared<State>())
{
    state_->dispatch = std::move(dispatch);
    state_->worker = std::thread([state = state_.get()] { state->context.run(); });
}

AsioScheduler::~AsioScheduler()
{
    state_->context.stop();
    state_->worker.join();
}

Milliseconds AsioScheduler::now_ms() const noexcept
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

IScheduler::Ticket AsioScheduler::schedule_after(Milliseconds delay, Task task)
{
    const auto now = Clock::now();
    const auto limit = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::time_point::max() - now);
    const auto due = now + std::chrono::milliseconds(std::clamp(delay, Milliseconds{0}, limit.count()));
    const std::scoped_lock lock(state_->mutex);
    const auto id = ++state_->next;
    auto& timer = state_->tasks.emplace(id, State::Entry{asio::steady_timer(state_->strand, due),
                                                        std::move(task)}).first->second.timer;
    try {
        timer.async_wait([state = state_.get(), weak = std::weak_ptr(state_), id](const asio::error_code& error) {
            if (error)
                return;
            state->dispatch([weak, id] {
                Task callback;
                if (const auto current = weak.lock()) {
                    const std::scoped_lock guard(current->mutex);
                    if (auto entry = current->tasks.extract(id))
                        callback = std::move(entry.mapped().task);
                }
                if (callback)
                    callback();
            });
        });
    } catch (...) {
        state_->tasks.erase(id);
        throw;
    }
    return id;
}

void AsioScheduler::cancel(Ticket ticket) noexcept
{
    // Destroying the timer cancels the wait; removing the task also gates an already queued UI callback.
    const std::scoped_lock lock(state_->mutex);
    state_->tasks.erase(ticket);
}

}
