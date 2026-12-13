#include "app/saucer_host.hpp"
#include "platform/win32_port_enumerator.hpp"
#include "platform/win32_scheduler.hpp"
#include "platform/win32_serial_port.hpp"
#include "platform/win32_window_helper.hpp"
#include "support/fake_scheduler.hpp"
#include <doctest/doctest.h>

#include <stdexcept>

#include <algorithm>
#include <dbt.h>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <wil/resource.h>

using namespace ydi;
using namespace std::chrono_literals;

namespace ydi::win32 {
struct SerialPortTestAccess {
    static bool adopt(SerialPort& serial, HANDLE handle, DWORD (*purge)(HANDLE))
    {
        return serial.adopt(handle, purge);
    }
};
}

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

TEST_CASE("periodic port scans preserve an in-flight result's generation" * doctest::test_suite("platform"))
{
    app::PortScanRequest scan;
    const auto in_flight = scan;
    for (int tick = 0; tick < 3; ++tick)
        CHECK_FALSE(scan.update(false, ""));
    CHECK(scan.generation == in_flight.generation);

    REQUIRE(scan.update(true, ""));
    CHECK(scan.generation == in_flight.generation + 1);
    CHECK_FALSE(scan.update(true, ""));
    REQUIRE(scan.update(true, "COM12"));
    CHECK(scan.connected == "COM12");
    CHECK(scan.generation == in_flight.generation + 2);
    REQUIRE(scan.update(true, "COM12", true));
    CHECK(scan.generation == in_flight.generation + 3);
    REQUIRE(scan.update(true, ""));
    CHECK(scan.connected.empty());
    CHECK(scan.generation == in_flight.generation + 4);
}

TEST_CASE("web_urls_allow_only_http_and_https" * doctest::test_suite("platform"))
{
    REQUIRE(win32::is_external_web_url("http://localhost:8080/"));
    REQUIRE(win32::is_external_web_url("HTTPS://example.test/中文?q=1#part"));
    for (const auto* value : {"file:///C:/Windows", "ms-settings://", "javascript:alert(1)",
                              "https://", "https:///missing", " https://test", "http://test\r\n",
                              "http://test\\local", "https://test/\"argument"})
        REQUIRE(!win32::is_external_web_url(value));
    REQUIRE(!win32::is_external_web_url(std::string_view("https://test\0file:", 18)));
}

TEST_CASE("window_coordinates_clamp_on_negative_and_small_work_areas" * doctest::test_suite("platform"))
{
    constexpr RECT area{-1920, -50, 0, 990};
    REQUIRE((win32::clamp_position({300, 2000}, area, 500, 250) == win32::WindowPosition{-500, 740}));
    REQUIRE((win32::clamp_position({-3000, -300}, area, 500, 250) == win32::WindowPosition{-1920, -50}));
    REQUIRE((win32::clamp_position({100, 100}, {0, 0, 300, 200}, 500, 250) == win32::WindowPosition{0, 0}));
}

TEST_CASE("scheduler_posts_once_and_can_cancel_a_queued_callback" * doctest::test_suite("platform"))
{
    Queue queue;
    win32::Scheduler scheduler([&](IScheduler::Task task) { queue.post(std::move(task)); });
    int calls = 0;
    const auto canceled = scheduler.schedule_after(0, [&] { ++calls; });
    auto queued = queue.take();
    scheduler.cancel(canceled);
    queued();
    REQUIRE(calls == 0);

    const auto started = scheduler.now_ms();
    scheduler.schedule_after(20, [&] { ++calls; });
    auto delivered = queue.take();
    REQUIRE(scheduler.now_ms() >= started + 20);
    delivered();
    delivered();
    REQUIRE(calls == 1);
}

TEST_CASE("device_changes_are_delivered_only_while_callback_is_bound" * doctest::test_suite("platform"))
{
    const auto hwnd = CreateWindowExW(0, L"STATIC", L"Device change test", WS_OVERLAPPEDWINDOW,
                                     0, 0, 500, 250, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    REQUIRE(hwnd);
    const std::unique_ptr<std::remove_pointer_t<HWND>, decltype(&DestroyWindow)> window(hwnd, DestroyWindow);
    win32::WindowHelper helper(window.get());
    int calls = 0;
    SendMessageW(hwnd, WM_DEVICECHANGE, DBT_DEVNODES_CHANGED, 0);
    helper.set_device_changed([&] { ++calls; });
    SendMessageW(hwnd, WM_DEVICECHANGE, DBT_DEVNODES_CHANGED, 0);
    REQUIRE(calls == 1);
    helper.set_device_changed({});
    SendMessageW(hwnd, WM_DEVICECHANGE, DBT_DEVNODES_CHANGED, 0);
    REQUIRE(calls == 1);
}

TEST_CASE("scheduler_retires_callbacks_after_destruction" * doctest::test_suite("platform"))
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
    REQUIRE(!ran);
}

TEST_CASE("window_destroy_retires_device_callback_while_helper_is_alive" * doctest::test_suite("platform"))
{
    const auto hwnd = CreateWindowExW(0, L"STATIC", L"Device change test", WS_OVERLAPPEDWINDOW,
                                     0, 0, 500, 250, nullptr, nullptr, nullptr, nullptr);
    REQUIRE(hwnd);
    win32::WindowHelper helper(hwnd);
    auto calls = std::make_shared<int>(0);
    const std::weak_ptr lifetime = calls;
    helper.set_device_changed([hwnd, calls] {
        ++*calls;
        DestroyWindow(hwnd);
        ++*calls;
    });
    CHECK(IsWindow(hwnd));
    SendMessageW(hwnd, WM_DEVICECHANGE, DBT_DEVNODES_CHANGED, 0);
    CHECK_FALSE(IsWindow(hwnd));
    CHECK(*calls == 2);
    CHECK_FALSE(helper.position());
    calls.reset();
    CHECK(lifetime.expired());
}

TEST_CASE("serial_rejects_non_com_device_paths" * doctest::test_suite("platform"))
{
    win32::SerialPort port([](IScheduler::Task) {});
    for (const auto* value : {"", "COM", "COM2\\..", "CON", "\\\\.\\PhysicalDrive0"}) {
        REQUIRE(!port.open(value, {}));
        REQUIRE(!port.is_open());
        REQUIRE(!port.error_message().empty());
    }
    REQUIRE(port.write("x") < 0);
    REQUIRE(port.read_available().empty());
}

TEST_CASE("available_port_names_are_unique_and_sorted" * doctest::test_suite("platform"))
{
    const auto ports = win32::enumerate_serial_ports();
    REQUIRE(std::ranges::is_sorted(ports, {}, &PortInfo::name));
    REQUIRE(std::ranges::adjacent_find(ports, {}, &PortInfo::name) == ports.end());
}

TEST_CASE("preferences_file_is_under_roaming_appdata" * doctest::test_suite("platform"))
{
    const auto path = win32::default_preferences_path();
    REQUIRE(path.is_absolute());
    REQUIRE(path.filename() == L"preferences.json");
    REQUIRE(path.parent_path().filename() == L"YDI_TTS");
    REQUIRE(path.parent_path().parent_path().filename() == L"Yidian");
}

TEST_CASE("bluetooth_port_evidence_matches_complete_components" * doctest::test_suite("platform"))
{
    using win32::PortDevice;
    using win32::PortKind;
    struct Sample {
        const char* name;
        PortDevice device;
        PortKind expected;
    };
    const Sample samples[]{
        {"Bluetooth instance", {.instance_id = LR"(BTHENUM\DEV_1)"}, PortKind::Bluetooth},
        {"BTH instance", {.instance_id = LR"(BTH\MS_BTHBRB)"}, PortKind::Bluetooth},
        {"Mixed case", {.instance_id = LR"(bThEnUm\Dev_1)"}, PortKind::Bluetooth},
        {"Enumerator", {.enumerator = L"BtH"}, PortKind::Bluetooth},
        {"Enumerator BTHENUM", {.enumerator = L"BTHENUM"}, PortKind::Bluetooth},
        {"Second hardware ID", {.hardware_ids = {L"Unknown", LR"(BTHENUM\DEV_1)"}}, PortKind::Bluetooth},
        {"Second compatible ID", {.compatible_ids = {L"Unknown", LR"(bth\ABC)"}}, PortKind::Bluetooth},
        {"Service", {.service = L"bThMoDeM"}, PortKind::Bluetooth},
        {"CH340", {.instance_id = LR"(USB\VID_1A86&PID_7523\1)"}, PortKind::Physical},
        {"CP2102", {.hardware_ids = {LR"(USB\VID_10C4&PID_EA60)"}}, PortKind::Physical},
        {"FTDI", {.instance_id = LR"(FTDIBUS\VID_0403+PID_6001\0)"}, PortKind::Physical},
        {"STM32 VCP", {.instance_id = LR"(USB\VID_0483&PID_5740\1)", .service = L"usbser"}, PortKind::Physical},
        {"usbser", {.service = L"usbser"}, PortKind::Unknown},
        {"Legacy COM", {.instance_id = LR"(ROOT\PORTS\0001)"}, PortKind::Unknown},
        {"Missing properties", {}, PortKind::Unknown},
        {"Similar service", {.service = L"BthModemHelper"}, PortKind::Unknown},
        {"Similar bus", {.instance_id = LR"(BTHENUM2\DEV_1)"}, PortKind::Unknown}
    };
    for (const auto& sample : samples) {
        CAPTURE(sample.name);
        REQUIRE(win32::classify_port(sample.device) == sample.expected);
    }

    for (const auto& [name, expected] : std::initializer_list<std::pair<std::wstring_view, PortKind>>{
             {LR"(\Device\BthModem0)", PortKind::Bluetooth},
             {LR"(\dEvIcE\bTHmoDem123)", PortKind::Bluetooth},
             {LR"(\Device\BthModemHelper)", PortKind::Unknown},
             {LR"(\Device\BthModem1x)", PortKind::Unknown},
             {LR"(\Device\BthModem)", PortKind::Unknown},
             {LR"(\Device\Serial0)", PortKind::Unknown}}) {
        REQUIRE(win32::classify_registry_port(name) == expected);
    }
}

TEST_CASE("bluetooth_merge_keeps_physical_ports_and_filters_every_scan" * doctest::test_suite("platform"))
{
    using win32::PortCandidate;
    using win32::PortKind;
    const PortCandidate bluetooth{{"COM7", "Bluetooth Serial Port"}, PortKind::Bluetooth};
    const PortCandidate physical{{"COM7", "蓝牙调试器 USB-UART"}, PortKind::Physical};
    const PortCandidate registry_unknown{{"COM7", ""}, PortKind::Unknown};
    const PortCandidate registry_bluetooth{{"COM8", ""}, PortKind::Bluetooth};
    const PortCandidate legacy{{"COM9", ""}, PortKind::Unknown};

    const std::array fallback{registry_unknown, registry_bluetooth};
    const std::array devices{bluetooth};
    REQUIRE(win32::merge_serial_ports(devices, fallback).empty());
    REQUIRE((win32::merge_serial_ports({}, fallback) == std::vector{registry_unknown.port}));
    const std::array with_legacy{registry_unknown, registry_bluetooth, legacy};
    REQUIRE((win32::merge_serial_ports(devices, with_legacy) == std::vector{legacy.port}));
    REQUIRE((win32::merge_serial_ports(devices, fallback, true) == std::vector{bluetooth.port}));
    REQUIRE((win32::merge_serial_ports({}, fallback, true) == std::vector{registry_unknown.port, registry_bluetooth.port}));
    REQUIRE((win32::merge_serial_ports(std::array{bluetooth, physical}, fallback) == std::vector{physical.port}));
    REQUIRE((win32::merge_serial_ports(std::array{physical, bluetooth}, fallback, true) == std::vector{physical.port}));
    REQUIRE((win32::merge_serial_ports(std::array{physical}, {}) == std::vector{physical.port}));
}

TEST_CASE("registry_only_com_port_survives_setupapi_arrival" * doctest::test_suite("platform"))
{
    using win32::PortCandidate;
    using win32::PortKind;
    const PortCandidate legacy{{"COM9", ""}, PortKind::Unknown};
    const PortCandidate usb{{"COM3", "USB-UART"}, PortKind::Physical};
    const PortCandidate usb_registry{{"COM3", ""}, PortKind::Unknown};
    REQUIRE((win32::merge_serial_ports({}, std::array{legacy}) == std::vector{legacy.port}));
    REQUIRE((win32::merge_serial_ports(std::array{usb}, std::array{legacy, usb_registry})
             == std::vector{usb.port, legacy.port}));
}

namespace {

class PipePair {
public:
    explicit PipePair(unsigned id)
    {
        const auto name = LR"(\\.\pipe\ydi-asio-test-)" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(id);
        peer.reset(CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE,
                                   1, 128 * 1024, 128 * 1024, 0, nullptr));
        REQUIRE(peer.get() != INVALID_HANDLE_VALUE);
        serial.reset(CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                 FILE_FLAG_OVERLAPPED, nullptr));
        REQUIRE(serial.get() != INVALID_HANDLE_VALUE);
        OVERLAPPED connect{};
        const auto result = ConnectNamedPipe(peer.get(), &connect);
        REQUIRE(((result || GetLastError() == ERROR_PIPE_CONNECTED)));
    }

    void send(std::string_view data)
    {
        auto* buffer = const_cast<char*>(data.data());
        REQUIRE(transfer(buffer, static_cast<DWORD>(data.size()), true) == data.size());
    }

    std::string receive(DWORD size)
    {
        std::string data(size, '\0');
        data.resize(transfer(data.data(), size, false));
        return data;
    }

    wil::unique_hfile serial;

private:
    DWORD transfer(char* buffer, DWORD size, bool writing)
    {
        const wil::unique_event event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        REQUIRE(event.get());
        OVERLAPPED io{};
        io.hEvent = event.get();
        DWORD transferred = 0;
        const auto done = writing ? WriteFile(peer.get(), buffer, size, &transferred, &io)
                                  : ReadFile(peer.get(), buffer, size, &transferred, &io);
        if (!done) {
            REQUIRE(GetLastError() == ERROR_IO_PENDING);
            if (WaitForSingleObject(event.get(), 2000) != WAIT_OBJECT_0) {
                CancelIoEx(peer.get(), &io);
                GetOverlappedResult(peer.get(), &io, &transferred, TRUE);
                FAIL("Named pipe transfer timed out");
            }
            REQUIRE(GetOverlappedResult(peer.get(), &io, &transferred, FALSE));
        }
        return transferred;
    }

    wil::unique_hfile peer;
};

DWORD allow_write(HANDLE)
{
    return ERROR_SUCCESS;
}

}

TEST_CASE("asio_serial_cancels_idle_read_and_tags_batches_by_completed_write" * doctest::test_suite("platform"))
{
    Queue queue;
    PipePair pipe(1);
    win32::SerialPort port([&](IScheduler::Task task) { queue.post(std::move(task)); });
    REQUIRE(win32::SerialPortTestAccess::adopt(port, pipe.serial.release(), allow_write));
    pipe.send("old");
    auto readable = queue.take(); // Read completed on the strand. Leave its UI delivery queued.
    REQUIRE(port.write("frame", 7) == 5);
    REQUIRE(pipe.receive(5) == "frame");
    pipe.send("ack");
    readable();

    auto received = port.read_available();
    if (received.size() == 1) {
        queue.take()();
        auto more = port.read_available();
        REQUIRE(more.size() == 1);
        received.push_back(std::move(more.front()));
    }
    REQUIRE(received.size() == 2);
    REQUIRE(received[0].after_write == 0);
    REQUIRE(received[0].bytes == "old");
    REQUIRE(received[1].after_write == 7);
    REQUIRE(received[1].bytes == "ack");
}

TEST_CASE("asio_serial_retires_queued_notifications_on_reopen" * doctest::test_suite("platform"))
{
    Queue queue;
    PipePair old(2);
    PipePair replacement(3);
    int events = 0;
    win32::SerialPort port([&](IScheduler::Task task) { queue.post(std::move(task)); });
    port.set_event_handler([&](auto) { ++events; });
    REQUIRE(win32::SerialPortTestAccess::adopt(port, old.serial.release(), allow_write));
    old.send("stale");
    auto stale = queue.take();
    port.close();
    auto closed = queue.take();
    REQUIRE(win32::SerialPortTestAccess::adopt(port, replacement.serial.release(), allow_write));
    stale();
    closed();
    REQUIRE(events == 0);
    REQUIRE(port.read_available().empty());
    REQUIRE(port.write("new", 11) == 3);
    REQUIRE(replacement.receive(3) == "new");
    replacement.send("a");
    queue.take()();
    REQUIRE(events == 1);
    const auto received = port.read_available();
    REQUIRE(received.size() == 1);
    REQUIRE(received.front().after_write == 11);
}

TEST_CASE("serial_reply_precedes_an_already_queued_timeout" * doctest::test_suite("platform"))
{
    Queue queue;
    PipePair pipe(5);
    test::FakeScheduler clock;
    auto port = std::make_shared<win32::SerialPort>([&](IScheduler::Task task) { queue.post(std::move(task)); });
    REQUIRE(win32::SerialPortTestAccess::adopt(*port, pipe.serial.release(), allow_write));
    std::optional<bool> finished;
    int responses = 0;
    SerialTransaction transaction(port, clock, nullptr, {
        .module_response = [&](Milliseconds) { ++responses; },
        .finished = [&](bool success, std::string) { finished = success; }
    });
    REQUIRE(transaction.start({{"frame", "测试"}}, 10));
    REQUIRE(pipe.receive(5) == "frame");
    pipe.send("\x4f");
    auto readable = queue.take();
    queue.post([&] { clock.advance(10 + FrameGapMs); });
    readable();
    CHECK(responses == 1);
    queue.take()();
    CHECK(finished == true);
    CHECK_FALSE(transaction.busy());
}

TEST_CASE("asio_serial_reports_purge_failure_and_receive_limit" * doctest::test_suite("platform"))
{
    Queue queue;
    PipePair pipe(4);
    std::vector<ISerialTransport::Event> events;
    win32::SerialPort port([&](IScheduler::Task task) { queue.post(std::move(task)); });
    port.set_event_handler([&](auto event) { events.push_back(event); });
    SUBCASE("Failed purge is terminal before write submission")
    {
        REQUIRE(win32::SerialPortTestAccess::adopt(port, pipe.serial.release(), +[](HANDLE) -> DWORD {
            return ERROR_ACCESS_DENIED;
        }));
        REQUIRE(port.write("frame", 1) == 5);
        queue.take()();
    }
    SUBCASE("Bytes above 64 KiB are discarded and reported")
    {
        REQUIRE(win32::SerialPortTestAccess::adopt(port, pipe.serial.release(), allow_write));
        pipe.send(std::string(64 * 1024 + 1, 'X'));
        auto readable = queue.take();
        queue.take()();
        readable();
        REQUIRE(port.error_message().contains("64 KiB"));
    }
    queue.take()();
    REQUIRE((events == std::vector{ISerialTransport::Event::Error}));
    REQUIRE(!port.is_open());
    REQUIRE(port.read_available().empty());
}

TEST_CASE("serial_close_retires_a_pending_pipe_write" * doctest::test_suite("platform"))
{
    Queue queue;
    PipePair pipe(6);
    std::vector<ISerialTransport::Event> events;
    win32::SerialPort port([&](IScheduler::Task task) { queue.post(std::move(task)); });
    port.set_event_handler([&](auto event) { events.push_back(event); });
    REQUIRE(win32::SerialPortTestAccess::adopt(port, pipe.serial.release(), allow_write));
    const Bytes frame(2 * 1024 * 1024, 'A');
    REQUIRE(port.write(frame, 1) == static_cast<std::ptrdiff_t>(frame.size()));
    REQUIRE(pipe.receive(1) == "A");
    port.close();
    queue.take()();
    CHECK_FALSE(port.is_open());
    CHECK(port.read_available().empty());
    CHECK(events == std::vector{ISerialTransport::Event::Closed});
}

TEST_CASE("asio_scheduler_cancels_future_wait_and_clamps_delay" * doctest::test_suite("platform"))
{
    Queue queue;
    win32::Scheduler scheduler([&](IScheduler::Task task) { queue.post(std::move(task)); });
    int calls = 0;
    const auto future = scheduler.schedule_after((std::numeric_limits<Milliseconds>::max)(), [&] { calls += 10; });
    scheduler.cancel(future);
    scheduler.schedule_after(-100, [&] { ++calls; });
    queue.take()();
    REQUIRE(calls == 1);
}
