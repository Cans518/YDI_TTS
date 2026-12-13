#include "app/saucer_host.hpp"

#include "app/bridge_state.hpp"
#include "platform/win32_detail.hpp"
#include "platform/win32_port_enumerator.hpp"
#include "platform/win32_scheduler.hpp"
#include "platform/win32_serial_port.hpp"
#include "platform/win32_window_helper.hpp"

#include <objidl.h>
#include <propidl.h>
#include <shlwapi.h>
#include <wrl.h>
#include <saucer/embedded/all.hpp>
#include <saucer/modules/stable/webview2.hpp>
#include <saucer/smartview.hpp>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace ydi::app {
namespace {

constexpr auto PortPollMs = 5000;
constexpr auto DefaultText = "你好，欢迎使用长风 TTS，当前语音播报清晰流畅。";
template<class T>
T require(saucer::result<T> result)
{
    if (!result)
        throw std::runtime_error(result.error().message());
    return std::move(*result);
}

constexpr auto CorruptPreferences = "偏好配置文件异常，已自动保留原文件并使用默认设置。";
constexpr auto UnsavedPreferences = "偏好设置保存失败，请检查数据目录权限或磁盘剩余空间。";

UiPreferences initial_preferences(const std::filesystem::path& path, std::string& error)
{
    UiPreferences values;
    if (!path.empty()) {
        auto loaded = load_preferences(path);
        if (loaded)
            values = std::move(*loaded);
        else if (loaded.error() == PreferencesLoadError::Corrupted)
            error = CorruptPreferences;
    }
    return values;
}

bool resolve_dark(Theme theme)
{
    return theme == Theme::Dark || (theme == Theme::System && win32::is_system_dark_mode());
}

class PortScanner {
public:
    struct Request {
        std::uint64_t generation;
        bool bluetooth;
        std::string connected;
    };
    using Complete = std::function<void(Request, std::vector<PortInfo>)>;

    explicit PortScanner(Complete complete)
        : thread_([this, complete = std::move(complete)](std::stop_token stop) {
            std::unique_lock lock(mutex_);
            while (wake_.wait(lock, stop, [this] { return pending_.has_value(); })) {
                auto request = std::move(*std::exchange(pending_, std::nullopt));
                lock.unlock();
                try {
                    auto ports = win32::enumerate_serial_ports(request.bluetooth);
                    if (!request.bluetooth && !request.connected.empty()
                        && std::ranges::find(ports, request.connected, &PortInfo::name) == ports.end()) {
                        auto all_ports = win32::enumerate_serial_ports(true);
                        const auto active = std::ranges::find(all_ports, request.connected, &PortInfo::name);
                        if (active != all_ports.end())
                            ports.push_back(std::move(*active));
                    }
                    if (!stop.stop_requested())
                        complete(std::move(request), std::move(ports));
                } catch (const std::exception&) {
                    // Keep the last successful list when a scan or its delivery fails.
                }
                lock.lock();
            }
        }) {}

    void submit(Request request)
    {
        const std::lock_guard lock(mutex_);
        pending_ = std::move(request);
        wake_.notify_one();
    }

private:
    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::optional<Request> pending_;
    std::jthread thread_;
};

class Host {
public:
    Host(saucer::application& app, const HostOptions& options, int& exit_code)
        : app_(app), options_(options), exit_code_(exit_code),
          preferences_path_(options_.smoke_test ? std::filesystem::path{} : win32::default_preferences_path()),
          dispatch_([this, life = std::weak_ptr(lifetime_)](IScheduler::Task task) {
              app_.post([this, life, task = std::move(task)] {
                  if (life.expired())
                      return;
                  task();
                  if (!life.expired() && ready_)
                      push_frames();
              });
          }),
          scheduler_(dispatch_),
          transport_(make_transport()),
          controller_(transport_, scheduler_, initial_preferences(preferences_path_, preferences_error_)),
          window_(require(saucer::window::create(std::addressof(app)))),
          native_(configure_window()),
          view_(require(saucer::smartview::create({.window = window_, .persistent_cookies = !options_.smoke_test,
              .browser_flags = {"--disable-background-networking"}})))
    {
        const auto prefs = controller_.snapshot().preferences;
        if (!options_.smoke_test) {
            preferences_writer_.emplace(preferences_path_, prefs, [this] {
                dispatch_([this] {
                    if (const auto status = preferences_writer_->status()) {
                        const std::string_view message = preferences_message(*status);
                        if (preferences_error_ != message) {
                            preferences_error_ = message;
                            queue_state_push();
                        }
                    }
                });
            });
        }
        port_scanner_.emplace([this](PortScanner::Request request, std::vector<PortInfo> ports) {
            dispatch_([this, request = std::move(request), ports = std::move(ports)]() mutable {
                if (request.generation != scan_generation_)
                    return;
                const auto state = controller_.snapshot();
                if (request.connected != state.connected_port) {
                    refresh_ports();
                    return;
                }
                controller_.update_ports(std::move(ports));
            });
        });
        if (prefs.window_x && prefs.window_y)
            native_.restore_position({*prefs.window_x, *prefs.window_y});
        native_.set_always_on_top(prefs.always_on_top);

        dark_ = resolve_dark(prefs.theme);
        view_.set_background(background());
        view_.set_context_menu(false);
        const auto browser = view_.native().controller;
        if (SUCCEEDED(browser->QueryInterface(IID_PPV_ARGS(&webview_controller_)))) {
            webview_controller_->put_ShouldDetectMonitorScaleChanges(FALSE);
            webview_controller_->put_BoundsMode(COREWEBVIEW2_BOUNDS_MODE_USE_RAW_PIXELS);
        }
        sync_viewport();
        window_->on<saucer::window::event::resize>([this](int, int) {
            // Apply physical bounds after Saucer has handled its resize event.
            dispatch_([this] { sync_viewport(); });
        });
        view_.on<saucer::webview::event::navigate>([](const saucer::navigation& event) {
            const auto url = event.url();
            if (!event.new_window() && url.scheme() == "saucer" && url.host() == "embedded")
                return saucer::policy::allow;
            return saucer::policy::block;
        });
        window_->on<saucer::window::event::close>([this] {
            persist_position();
            return saucer::policy::allow;
        });

        expose_rpc();
        controller_.set_state_changed([this](UiState state) {
            if (preferences_writer_)
                preferences_writer_->submit(state.preferences);
            queue_state_push();
        });
        controller_.set_text(DefaultText);
        refresh_ports();
        schedule_poll();

        view_.embed(saucer::embedded::all());
        view_.serve("/index.html");
        watchdog_ = scheduler_.schedule_after(10000, [this] {
            std::fputs("WebView initialization timed out.\n", stderr);
            exit_code_ = 1;
            window_->close();
        });
        native_.set_device_changed([this] { queue_port_refresh(); });
    }

    ~Host()
    {
        native_.set_device_changed({});
        lifetime_.reset();
        port_scanner_.reset();
        preferences_writer_.reset();
    }

private:
    std::shared_ptr<ISerialTransport> make_transport()
    {
        return std::make_shared<win32::SerialPort>(dispatch_);
    }

    saucer::color background() const
    {
        return dark_ ? saucer::color{19, 27, 23, 255} : saucer::color{255, 254, 250, 255};
    }

    HWND configure_window()
    {
        window_->set_title(Title);
        window_->set_decorations(saucer::window::decoration::none);
        window_->set_resizable(false);
        const saucer::size size{win32::WindowHelper::Width, win32::WindowHelper::Height};
        window_->set_size(size);
        window_->set_min_size(size);
        window_->set_max_size(size);
        return window_->native().hwnd;
    }

    void sync_viewport()
    {
        const auto hwnd = window_->native().hwnd;
        RECT client{};
        if (IsIconic(hwnd) || !GetClientRect(hwnd, &client))
            return;
        if (webview_controller_) {
            // Chromium's automatic scale can include a system text-scale factor.
            webview_controller_->put_RasterizationScale(static_cast<double>(GetDpiForWindow(hwnd)) / 96.0);
        }
        view_.native().controller->put_Bounds(client);
    }

    glz::raw_json snapshot() const
    {
        auto state = controller_.snapshot();
        return serialize_state(state, dark_, options_.smoke_test,
                               options_.smoke_test, clock_offset_, preferences_error_);
    }

    static const char* preferences_message(PreferencesUpdate result)
    {
        switch (result) {
        case PreferencesUpdate::Saved: return "";
        case PreferencesUpdate::Corrupted: return CorruptPreferences;
        case PreferencesUpdate::Failed: return UnsavedPreferences;
        }
        return UnsavedPreferences;
    }

    void persist_position()
    {
        if (!preferences_writer_)
            return;
        if (const auto pos = native_.position()) {
            auto values = controller_.snapshot().preferences;
            values.window_x = pos->x;
            values.window_y = pos->y;
            preferences_writer_->submit(values);
        }
        if (const auto result = preferences_writer_->flush()) {
            const std::string_view error = preferences_message(*result);
            if (!error.empty() && error != preferences_error_)
                MessageBoxW(window_->native().hwnd, win32::detail::widen(error).c_str(), L"长风 TTS",
                            MB_OK | MB_ICONWARNING);
        }
    }

    void refresh_ports()
    {
        const auto state = controller_.snapshot();
        port_scanner_->submit({++scan_generation_, state.preferences.show_bluetooth_ports, state.connected_port});
        const auto dark = resolve_dark(state.preferences.theme);
        if (dark != dark_) {
            dark_ = dark;
            view_.set_background(background());
            queue_state_push();
        }
    }

    void queue_port_refresh()
    {
        if (!options_.smoke_test && !std::exchange(refresh_queued_, true)) {
            dispatch_([this] {
                refresh_queued_ = false;
                refresh_ports();
            });
        }
    }

    void schedule_poll()
    {
        scheduler_.schedule_after(PortPollMs, [this] {
            refresh_ports();
            schedule_poll();
        });
    }

    void queue_state_push()
    {
        if (!ready_ || std::exchange(state_push_queued_, true))
            return;
        dispatch_([this] {
            state_push_queued_ = false;
            view_.execute("window.__YDI_ON_STATE__?.({})", snapshot());
        });
    }

    void push_frames()
    {
        const auto& log = controller_.frame_log();
        if (!frame_subscription_.changed(log))
            return;
        view_.execute("window.__YDI_ON_FRAMES__?.({})", serialize_frames(log));
    }

    void ready()
    {
        if (std::exchange(ready_, true))
            return;

        window_->show();
        queue_state_push();
        if (options_.smoke_test) {
            scheduler_.schedule_after(400, [this] {
                const auto hwnd = window_->native().hwnd;
                RECT rect{};
                const auto dpi = static_cast<int>(GetDpiForWindow(hwnd));
                if (IsWindowVisible(hwnd) && GetClientRect(hwnd, &rect)
                    && rect.right == MulDiv(win32::WindowHelper::Width, dpi, 96)
                    && rect.bottom == MulDiv(win32::WindowHelper::Height, dpi, 96)
                    && window_->decorations() == saucer::window::decoration::none && !window_->resizable()) {
                    exit_code_ = 0;
                    view_.execute("document.getElementById('close-app').click()");
                } else {
                    window_->close();
                }
            });
        } else {
            scheduler_.cancel(watchdog_);
        }
    }

    bool copy_to_clipboard(std::string_view utf8)
    {
        const auto text = win32::detail::widen(utf8);
        if (text.empty())
            return false;
        const auto size = (text.size() + 1) * sizeof(wchar_t);
        auto data = GlobalAlloc(GMEM_MOVEABLE, size);
        if (!data)
            return false;
        const auto buffer = GlobalLock(data);
        bool copied = false;
        if (buffer) {
            std::memcpy(buffer, text.c_str(), size);
            GlobalUnlock(data);
            if (OpenClipboard(window_->native().hwnd)) {
                copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, data);
                CloseClipboard();
            }
        }
        if (!copied)
            GlobalFree(data);
        return copied;
    }

    bool set_theme(std::string_view name)
    {
        constexpr std::string_view names[]{"light", "dark", "system"};
        const auto match = std::ranges::find(names, name);
        if (match == std::end(names))
            return false;
        auto prefs = controller_.snapshot().preferences;
        prefs.theme = static_cast<Theme>(match - std::begin(names));
        dark_ = resolve_dark(prefs.theme);
        view_.set_background(background());
        controller_.set_preferences(std::move(prefs));
        return true;
    }


    void expose_rpc()
    {
        view_.expose("ui_ready", [this] { ready(); });
        view_.expose("ui_failed", [this](const std::string& message) {
            std::fprintf(stderr, "WebView UI: %s\n", message.c_str());
            exit_code_ = 1;
            if (options_.smoke_test)
                dispatch_([this] { window_->close(); });
            else
                window_->show();
        });
        view_.expose("get_initial_state", [this] {
            return snapshot();
        });
        view_.expose("refresh_ports", [this] { refresh_ports(); return snapshot(); });
        view_.expose("select_port", [this](const std::string& port) { return controller_.select_port(port); });
        view_.expose("toggle_port", [this] {
            if (!controller_.snapshot().connected())
                return controller_.open_port();
            controller_.close_port();
            refresh_ports();
            return true;
        });
        view_.expose("set_text", [this](std::string text) { controller_.set_text(std::move(text)); });
        view_.expose("send_speech", [this] { return controller_.send_speech(); });
        view_.expose("test_connection", [this] { return controller_.test_connection(); });
        view_.expose("set_volume_level", [this](int level) { controller_.set_volume_level(level); });
        view_.expose("apply_volume", [this] { return controller_.apply_volume(); });
        view_.expose("set_speed_level", [this](int level) { controller_.set_speed_level(level); });
        view_.expose("apply_speed", [this] { return controller_.apply_speed(); });
        view_.expose("set_sound_selection", [this](int voice_id, int pitch_level) {
            return controller_.set_sound_selection({voice_id, pitch_level});
        });
        view_.expose("reset_sound_selection", [this] { controller_.reset_sound_selection(); });
        view_.expose("apply_sound", [this] { return controller_.apply_sound(); });
        view_.expose("read_configuration", [this] { return controller_.read_configuration(); });
        view_.expose("set_theme", [this](const std::string& theme) { return set_theme(theme); });
        view_.expose("set_always_on_top", [this](bool enabled) {
            native_.set_always_on_top(enabled);
            auto values = controller_.snapshot().preferences;
            values.always_on_top = enabled;
            controller_.set_preferences(std::move(values));
        });
        view_.expose("set_remember_preferred_port", [this](bool enabled) {
            auto values = controller_.snapshot().preferences;
            values.remember_preferred_port = enabled;
            controller_.set_preferences(std::move(values));
        });
        view_.expose("set_show_bluetooth_ports", [this](bool enabled) {
            controller_.set_show_bluetooth_ports(enabled);
            refresh_ports();
        });
        view_.expose("add_quick_phrase", [this](std::string text) {
            return controller_.add_quick_phrase(std::move(text));
        });
        view_.expose("remove_quick_phrase", [this](const std::string& text) {
            auto values = controller_.snapshot().preferences;
            if (!std::erase(values.quick_phrases, text))
                return false;
            controller_.set_preferences(std::move(values));
            return true;
        });
        view_.expose("clear_recent_history", [this] { controller_.clear_recent_history(); });
        view_.expose("get_frame_log", [this] { return serialize_frames(controller_.frame_log()); });
        view_.expose("set_frame_log_visible", [this](bool visible) {
            const auto& log = controller_.frame_log();
            frame_subscription_.set_visible(visible, log);
            return visible ? serialize_frames(log) : glz::raw_json{"null"};
        });
        view_.expose("copy_frame_log", [this] { return copy_to_clipboard(controller_.frame_log().copy_text()); });
        view_.expose("copy_frame_hex", [this](const std::string& hex) {
            // Copy the displayed bytes even if the live log has since rolled over.
            return hex.find_first_not_of("0123456789ABCDEF ") == std::string::npos && copy_to_clipboard(hex);
        });
        view_.expose("clear_frame_log", [this] { controller_.clear_frame_log(); });
        view_.expose("start_window_drag", [this] { dispatch_([this] { window_->start_drag(); }); });
        view_.expose("minimize_window", [this] { dispatch_([this] { native_.minimize(); }); });
        view_.expose("close_app", [this] { dispatch_([this] { window_->close(); }); });
        view_.expose("open_external_url", win32::open_external_url);
    }

    saucer::application& app_;
    const HostOptions& options_;
    int& exit_code_;
    std::filesystem::path preferences_path_;
    std::string preferences_error_;
    std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
    UiDispatcher dispatch_;
    win32::Scheduler scheduler_;
    const Milliseconds clock_offset_ = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count() - scheduler_.now_ms();
    std::shared_ptr<ISerialTransport> transport_;
    TtsController controller_;
    std::shared_ptr<saucer::window> window_;
    win32::WindowHelper native_;
    saucer::smartview view_;
    Microsoft::WRL::ComPtr<ICoreWebView2Controller3> webview_controller_;
    IScheduler::Ticket watchdog_ = 0;
    bool ready_ = false;
    bool dark_ = false;
    bool refresh_queued_ = false;
    bool state_push_queued_ = false;
    FrameSubscription frame_subscription_;
    std::uint64_t scan_generation_ = 0;
    std::optional<PortScanner> port_scanner_;
    std::optional<PreferencesWriter> preferences_writer_;
};

}

int run_host(const HostOptions& options)
{
    const auto id = options.smoke_test
        ? "cn.ydich.tts.preview." + std::to_string(GetCurrentProcessId())
        : "cn.ydich.tts";
    auto app = require(saucer::application::create({.id = id}));
    int exit_code = options.smoke_test ? 1 : 0;
    app.run([&](saucer::application* running) -> coco::stray {
        std::unique_ptr<Host> host;
        try {
            host = std::make_unique<Host>(*running, options, exit_code);
        } catch (const std::exception& error) {
            OutputDebugStringA(error.what());
            std::fputs(error.what(), stderr);
            exit_code = 1;
            running->quit();
        }
        co_await running->finish();
    });
    return exit_code;
}

}
