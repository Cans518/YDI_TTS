#include "platform/win32_port_enumerator.hpp"
#include "platform/win32_scheduler.hpp"
#include "platform/win32_serial_port.hpp"
#include "platform/win32_window_helper.hpp"
#include "support/test.hpp"

#include <algorithm>
#include <dbt.h>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>

using namespace ydi;
using namespace std::chrono_literals;

namespace {

class Queue {
public:
    void post(IScheduler::Task task)
    {
        const std::scoped_lock lock(mutex_);
        tasks_.push_back(std::move(task));
        ready_.notify_one();
    }

    IScheduler::Task take()
    {
        std::unique_lock lock(mutex_);
        if (!ready_.wait_for(lock, 2s, [this] { return !tasks_.empty(); }))
            throw std::runtime_error("UI callback was not posted");
        auto task = std::move(tasks_.front());
        tasks_.pop_front();
        return task;
    }

private:
    std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<IScheduler::Task> tasks_;
};

}

TEST(platform, web_urls_allow_only_http_and_https)
{
    CHECK(win32::is_external_web_url("http://localhost:8080/"));
    CHECK(win32::is_external_web_url("HTTPS://example.test/中文?q=1#part"));
    for (const auto* value : {"file:///C:/Windows", "ms-settings://", "javascript:alert(1)",
                              "https://", "https:///missing", " https://test", "http://test\r\n",
                              "http://test\\local", "https://test/\"argument"})
        CHECK(!win32::is_external_web_url(value));
    CHECK(!win32::is_external_web_url(std::string_view("https://test\0file:", 18)));
}

TEST(platform, window_coordinates_clamp_on_negative_and_small_work_areas)
{
    constexpr RECT area{-1920, -50, 0, 990};
    CHECK(win32::clamp_position({300, 2000}, area, 500, 250) == win32::WindowPosition{-500, 740});
    CHECK(win32::clamp_position({-3000, -300}, area, 500, 250) == win32::WindowPosition{-1920, -50});
    CHECK(win32::clamp_position({100, 100}, {0, 0, 300, 200}, 500, 250) == win32::WindowPosition{0, 0});
}

TEST(platform, scheduler_posts_once_and_can_cancel_a_queued_callback)
{
    Queue queue;
    win32::Scheduler scheduler([&](IScheduler::Task task) { queue.post(std::move(task)); });
    int calls = 0;
    const auto canceled = scheduler.schedule_after(0, [&] { ++calls; });
    auto queued = queue.take();
    scheduler.cancel(canceled);
    queued();
    CHECK(calls == 0);

    const auto started = scheduler.now_ms();
    scheduler.schedule_after(20, [&] { ++calls; });
    auto delivered = queue.take();
    CHECK(scheduler.now_ms() >= started + 20);
    delivered();
    delivered();
    CHECK(calls == 1);
}

TEST(platform, device_changes_are_delivered_only_while_callback_is_bound)
{
    const auto hwnd = CreateWindowExW(0, L"STATIC", L"Device change test", WS_OVERLAPPEDWINDOW,
                                     0, 0, 500, 250, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(hwnd);
    const std::unique_ptr<std::remove_pointer_t<HWND>, decltype(&DestroyWindow)> window(hwnd, DestroyWindow);
    win32::WindowHelper helper(window.get());
    int calls = 0;
    SendMessageW(hwnd, WM_DEVICECHANGE, DBT_DEVNODES_CHANGED, 0);
    helper.set_device_changed([&] { ++calls; });
    SendMessageW(hwnd, WM_DEVICECHANGE, DBT_DEVNODES_CHANGED, 0);
    CHECK(calls == 1);
    helper.set_device_changed({});
    SendMessageW(hwnd, WM_DEVICECHANGE, DBT_DEVNODES_CHANGED, 0);
    CHECK(calls == 1);
}

TEST(platform, scheduler_retires_callbacks_after_destruction)
{
    Queue queue;
    IScheduler::Task queued;
    bool ran = false;
    {
        win32::Scheduler scheduler([&](IScheduler::Task task) { queue.post(std::move(task)); });
        scheduler.schedule_after(0, [&] { ran = true; });
        queued = queue.take();
    }
    queued();
    CHECK(!ran);
}

TEST(platform, serial_rejects_non_com_device_paths)
{
    win32::SerialPort port([](IScheduler::Task) {});
    for (const auto* value : {"", "COM", "COM2\\..", "CON", "\\\\.\\PhysicalDrive0"}) {
        CHECK(!port.open(value, {}));
        CHECK(!port.is_open());
        CHECK(!port.error_message().empty());
    }
    CHECK(port.write("x") < 0);
    CHECK(port.read_available().empty());
}

TEST(platform, available_port_names_are_unique_and_sorted)
{
    const auto ports = win32::enumerate_ports();
    CHECK(std::ranges::is_sorted(ports, {}, &PortInfo::name));
    CHECK(std::ranges::adjacent_find(ports, {}, &PortInfo::name) == ports.end());
}

TEST(platform, preferences_file_is_under_roaming_appdata)
{
    const auto path = win32::default_preferences_path();
    CHECK(path.is_absolute());
    CHECK(path.filename() == L"preferences.json");
    CHECK(path.parent_path().filename() == L"YDI_TTS");
    CHECK(path.parent_path().parent_path().filename() == L"Yidian");
}
