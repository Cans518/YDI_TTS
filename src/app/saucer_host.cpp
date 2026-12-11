#include "app/saucer_host.hpp"

#include "app/bridge_state.hpp"
#include "platform/win32_port_enumerator.hpp"
#include "platform/win32_scheduler.hpp"
#include "platform/win32_serial_port.hpp"
#include "platform/win32_window_helper.hpp"

#include <objidl.h>
#include <propidl.h>
#include <wrl.h>
#include <saucer/embedded/all.hpp>
#include <saucer/modules/stable/webview2.hpp>
#include <saucer/smartview.hpp>

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace ydi::app {
namespace {

constexpr auto ReadyFallbackMs = 1200;
constexpr auto PortPollMs = 1500;
constexpr auto DemoPort = "COM99";

class DemoTransport final : public ISerialTransport {
public:
    DemoTransport(IScheduler& scheduler, bool wait) : scheduler_(scheduler), wait_(wait) {}

    bool open(std::string_view port, const SerialSettings&) override { return open_ = port == DemoPort; }
    void close() noexcept override
    {
        scheduler_.cancel(reply_);
        received_.clear();
        open_ = false;
    }
    bool is_open() const noexcept override { return open_; }
    bool can_read() const noexcept override { return open_; }
    bool can_write() const noexcept override { return open_; }
    Bytes read_available() override { return std::exchange(received_, {}); }
    std::string error_message() const override { return "演示端口未连接"; }

    std::ptrdiff_t write(ByteView frame) override
    {
        if (!open_)
            return -1;
        Bytes reply = "\x4f";
        if (frame == read_configuration_frame())
            reply.assign("\x5f\xa8\x03\x12\x08\x05\x63\x01\x01\x02\x00\x00\x00\x00\x00\x00\x00\x01", 18);
        const bool speech = frame.size() > 5 && frame[3] == '\x01' && frame[5] != '[';
        const auto delay = wait_ && speech ? 3500 : 15;
        scheduler_.cancel(reply_);
        reply_ = scheduler_.schedule_after(delay, [this, reply = std::move(reply), handler = event_handler()] {
            received_ += reply;
            if (handler)
                handler(Event::Readable);
        });
        return static_cast<std::ptrdiff_t>(frame.size());
    }

    ~DemoTransport() override { close(); }

private:
    IScheduler& scheduler_;
    bool wait_;
    bool open_ = false;
    IScheduler::Ticket reply_ = 0;
    Bytes received_;
};

template<class T>
T require(saucer::result<T> result)
{
    if (!result)
        throw std::runtime_error(result.error().message());
    return std::move(*result);
}

UiPreferences initial_preferences(const std::filesystem::path& path, std::string_view demo)
{
    auto values = path.empty() ? UiPreferences{} : load_preferences(path).value_or(UiPreferences{});
    if (demo.starts_with("dark-"))
        values.theme = Theme::Dark;
    return values;
}

bool resolve_dark(Theme theme)
{
    return theme == Theme::Dark || (theme == Theme::System && win32::is_system_dark_mode());
}

class Host {
public:
    Host(saucer::application& app, const HostOptions& options, int& exit_code)
        : app_(app), options_(options), exit_code_(exit_code),
          preferences_path_(demo_mode() ? std::filesystem::path{} : win32::default_preferences_path()),
          saved_preferences_(initial_preferences(preferences_path_, options_.demo_state)),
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
          transport_(demo_mode()
              ? std::shared_ptr<ISerialTransport>(std::make_shared<DemoTransport>(scheduler_, options_.demo_state == "speech-wait"))
              : std::make_shared<win32::SerialPort>(dispatch_)),
          controller_(transport_, scheduler_, saved_preferences_),
          window_(require(saucer::window::create(std::addressof(app)))),
          native_(configure_window(), [this] { queue_port_refresh(); }),
          view_(require(saucer::smartview::create({.window = window_, .persistent_cookies = !demo_mode(),
              .browser_flags = {"--disable-background-networking"}})))
    {
        const auto& prefs = saved_preferences_;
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
            persist(state.preferences);
            queue_state_push();
        });
        refresh_ports();
        setup_demo();
        schedule_poll();

        view_.embed(saucer::embedded::all());
        view_.serve("/index.html");
        ready_fallback_ = scheduler_.schedule_after(ReadyFallbackMs, [this] { window_->show(); });
        if (options_.smoke_test)
            scheduler_.schedule_after(10000, [this] {
                std::fputs("Smoke test timed out waiting for ui_ready.\n", stderr);
                window_->close();
            });
    }

    ~Host()
    {
        lifetime_.reset();
    }

private:
    bool demo_mode() const { return options_.smoke_test || !options_.demo_state.empty(); }

    saucer::color background() const
    {
        return dark_ ? saucer::color{25, 37, 31, 255} : saucer::color{255, 254, 250, 255};
    }

    HWND configure_window()
    {
        window_->set_title(Title);
        window_->set_decorations(saucer::window::decoration::none);
        window_->set_resizable(false);
        window_->set_size({win32::WindowHelper::Width, win32::WindowHelper::Height});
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

    Json snapshot() const { return serialize_state(controller_.snapshot(), dark_, options_.demo_state, options_.smoke_test); }

    void persist(const UiPreferences& values)
    {
        if (!preferences_path_.empty() && values != saved_preferences_ && save_preferences(preferences_path_, values))
            saved_preferences_ = values;
    }

    void persist_position()
    {
        if (const auto pos = native_.position()) {
            auto values = controller_.snapshot().preferences;
            values.window_x = pos->x;
            values.window_y = pos->y;
            persist(values);
        }
    }

    void refresh_ports()
    {
        if (demo_mode())
            controller_.update_ports({{DemoPort, "长风 TTS · 演示端口"}});
        else
            controller_.update_ports(win32::enumerate_ports());

        const auto dark = resolve_dark(controller_.snapshot().preferences.theme);
        if (dark != dark_) {
            dark_ = dark;
            view_.set_background(background());
            queue_state_push();
        }
    }

    void queue_port_refresh()
    {
        if (!demo_mode() && !std::exchange(refresh_queued_, true)) {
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
        auto text = log.copy_text();
        if (text == last_frames_)
            return;
        last_frames_ = std::move(text);
        view_.execute("window.__YDI_ON_FRAMES__?.({})", serialize_frames(log));
    }

    void ready()
    {
        if (std::exchange(ready_, true))
            return;

        scheduler_.cancel(ready_fallback_);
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
                    && window_->decorations() == saucer::window::decoration::none && !window_->resizable())
                    exit_code_ = 0;
                window_->close();
            });
        }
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

    void setup_demo()
    {
        const auto& demo = options_.demo_state;
        if (demo.empty() || demo == "ready" || demo == "context-menu")
            return;
        controller_.open_port();
        if (demo == "read-config")
            controller_.read_configuration();
        else if (demo == "speech-wait") {
            controller_.set_text("长风语音模块演示");
            controller_.send_speech();
        } else if (demo == "frame-drawer")
            controller_.test_connection();
    }

    void expose_rpc()
    {
        view_.expose("ui_ready", [this] { ready(); });
        view_.expose("get_initial_state", [this] { return snapshot(); });
        view_.expose("refresh_ports", [this] { refresh_ports(); return snapshot(); });
        view_.expose("select_port", [this](const std::string& port) { return controller_.select_port(port); });
        view_.expose("toggle_port", [this] {
            if (!controller_.snapshot().connected())
                return controller_.open_port();
            controller_.close_port();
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
    UiPreferences saved_preferences_;
    std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
    UiDispatcher dispatch_;
    win32::Scheduler scheduler_;
    std::shared_ptr<ISerialTransport> transport_;
    TtsController controller_;
    std::shared_ptr<saucer::window> window_;
    win32::WindowHelper native_;
    saucer::smartview view_;
    Microsoft::WRL::ComPtr<ICoreWebView2Controller3> webview_controller_;
    IScheduler::Ticket ready_fallback_ = 0;
    bool ready_ = false;
    bool dark_ = false;
    bool refresh_queued_ = false;
    bool state_push_queued_ = false;
    std::string last_frames_;
};

}

int run_host(const HostOptions& options)
{
    const auto id = options.smoke_test || !options.demo_state.empty()
        ? "cn.ydich.tts.preview." + std::to_string(GetCurrentProcessId()) : "cn.ydich.tts";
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
