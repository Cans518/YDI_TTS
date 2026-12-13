#include "app/saucer_host.hpp"

#include "app/bridge_state.hpp"
#include "platform/asio_scheduler.hpp"
#include "platform/platform_host.hpp"

#include <saucer/embedded/all.hpp>
#include <saucer/smartview.hpp>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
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
#ifdef _WIN32
constexpr auto UnsavedPreferences = "偏好设置保存失败，请检查数据目录权限或磁盘剩余空间。";
#else
constexpr auto UnsavedPreferences = "偏好设置保存失败，请检查目录权限或磁盘剩余空间。";
#endif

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
    return theme == Theme::Dark || (theme == Theme::System && platform::is_system_dark_mode());
}

class PortScanner {
public:
    using Complete = std::function<void(PortScanRequest, std::vector<PortInfo>)>;

    explicit PortScanner(Complete complete)
        : thread_([this, complete = std::move(complete)] {
            std::unique_lock lock(mutex_);
            for (;;) {
                wake_.wait(lock, [this] { return stopping_ || pending_.has_value(); });
                if (stopping_)
                    return;
                auto request = std::move(*std::exchange(pending_, std::nullopt));
                lock.unlock();
                try {
                    auto ports = platform::enumerate_serial_ports(request.bluetooth);
                    if (ports && !request.bluetooth && !request.connected.empty()
                        && std::ranges::find(*ports, request.connected, &PortInfo::name) == ports->end()) {
                        if (auto all_ports = platform::enumerate_serial_ports(true)) {
                            const auto active = std::ranges::find(*all_ports, request.connected, &PortInfo::name);
                            if (active != all_ports->end())
                                ports->push_back(std::move(*active));
                        }
                    }
                    if (ports)
                        complete(std::move(request), std::move(*ports));
                } catch (const std::exception&) {
                    // Keep the last successful list when a scan or its delivery fails.
                }
                lock.lock();
            }
        }) {}

    ~PortScanner()
    {
        {
            const std::lock_guard lock(mutex_);
            stopping_ = true;
        }
        wake_.notify_one();
        thread_.join();
    }

    void submit(PortScanRequest request)
    {
        const std::lock_guard lock(mutex_);
        pending_ = std::move(request);
        wake_.notify_one();
    }

private:
    std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<PortScanRequest> pending_;
    bool stopping_ = false;
    std::thread thread_;
};

class Host {
    enum class CloseState { Open, Confirming, Confirmed };

public:
    Host(saucer::application& app, const HostOptions& options, int& exit_code)
        : app_(app), options_(options), exit_code_(exit_code),
          preferences_path_(options_.smoke_test ? std::filesystem::path{} : platform::default_preferences_path()),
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
          transport_(platform::make_serial_port(dispatch_)),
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
        port_scanner_.emplace([this](PortScanRequest request, std::vector<PortInfo> ports) {
            dispatch_([this, generation = request.generation, ports = std::move(ports)]() mutable {
                if (generation == port_scan_.generation)
                    controller_.update_ports(std::move(ports));
            });
        });
        if (prefs.window_x && prefs.window_y)
            native_.restore_position({*prefs.window_x, *prefs.window_y});
        if (native_.supports_always_on_top())
            native_.set_always_on_top(prefs.always_on_top);

        dark_ = resolve_dark(prefs.theme);
        view_.set_background(background());
        view_.set_context_menu(false);
        view_.on<saucer::webview::event::navigate>([](const saucer::navigation& event) {
            const auto url = event.url();
            if (!event.new_window() && url.scheme() == "saucer" && url.host() == "embedded")
                return saucer::policy::allow;
            return saucer::policy::block;
        });
        window_->on<saucer::window::event::close>([this] { return before_close(); });

        expose_rpc();
        controller_.set_state_changed([this](UiState state) {
            if (port_scan_.update(state.preferences.show_bluetooth_ports, state.connected_port))
                port_scanner_->submit(port_scan_);
            if (preferences_writer_)
                preferences_writer_->submit(state.preferences);
            queue_state_push();
        });
        controller_.set_text(DefaultText);
        refresh_ports();
        schedule_poll();

        auto embedded = saucer::embedded::all();
        native_.apply_icon(embedded.at("/icons/cn.ydich.tts.png").content);
        view_.embed(std::move(embedded));
        native_.configure_view(view_, dispatch_);
        view_.serve("/index.html");
        watchdog_ = scheduler_.schedule_after(10000, [this] {
            std::fputs("WebView initialization timed out.\n", stderr);
            exit_code_ = 1;
            app_.quit();
        });
        native_.set_device_changed([this] { queue_port_refresh(); });
        if (preferences_writer_)
            native_.set_will_terminate([this] { persist_preferences(); });
    }

    ~Host()
    {
        native_.set_will_terminate({});
        native_.set_device_changed({});
        lifetime_.reset();
        window_->off(saucer::window::event::close);
        port_scanner_.reset();
        preferences_writer_.reset();
    }

private:
    saucer::color background() const
    {
        return dark_ ? saucer::color{19, 27, 23, 255} : saucer::color{255, 254, 250, 255};
    }

    saucer::window& configure_window()
    {
        window_->set_title(Title);
        window_->set_resizable(false);
        window_->set_decorations(saucer::window::decoration::none);
        const saucer::size size{platform::WindowHost::Width, platform::WindowHost::Height};
        window_->set_size(size);
        window_->set_min_size(size);
        window_->set_max_size(size);
        return *window_;
    }

    glz::raw_json snapshot() const
    {
        auto state = controller_.snapshot();
        const bool supports_pin = native_.supports_always_on_top();
        state.preferences.always_on_top &= supports_pin;
        return serialize_state(state, dark_, options_.smoke_test,
                               options_.smoke_test, supports_pin, clock_offset_, preferences_error_);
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

    std::string_view persist_preferences()
    {
        if (!preferences_writer_)
            return {};
        auto values = controller_.snapshot().preferences;
        if (const auto pos = native_.position()) {
            values.window_x = pos->x;
            values.window_y = pos->y;
        }
        preferences_writer_->submit(values);
        const auto result = preferences_writer_->flush();
        return result ? preferences_message(*result) : "";
    }

    saucer::policy before_close()
    {
        if (close_state_ == CloseState::Confirmed)
            return saucer::policy::allow;
        if (close_state_ == CloseState::Confirming)
            return saucer::policy::block;

        const auto error = persist_preferences();
        if (error.empty())
            return saucer::policy::allow;

        close_state_ = CloseState::Confirming;
        if (native_.defer_close_for_warning(error, [this, life = std::weak_ptr(lifetime_)] {
                if (!life.expired()) {
                    close_state_ = CloseState::Confirmed;
                    window_->close();
                }
            }))
            return saucer::policy::block;
        close_state_ = CloseState::Confirmed;
        return saucer::policy::allow;
    }

    void refresh_ports(bool force = false)
    {
        const auto state = controller_.snapshot();
        port_scan_.update(state.preferences.show_bluetooth_ports, state.connected_port, force);
        port_scanner_->submit(port_scan_);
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
                if (native_.has_fixed_size() && window_->decorations() == saucer::window::decoration::none
                    && !window_->resizable()) {
                    exit_code_ = 0;
                    view_.execute("document.getElementById('close-app').click()");
                } else {
                    std::fputs("Unexpected WebView window geometry.\n", stderr);
                    window_->close();
                }
            });
        } else {
            scheduler_.cancel(watchdog_);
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
        view_.expose("refresh_ports", [this] { refresh_ports(true); return snapshot(); });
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
            if (!native_.supports_always_on_top())
                return false;
            native_.set_always_on_top(enabled);
            auto values = controller_.snapshot().preferences;
            values.always_on_top = enabled;
            controller_.set_preferences(std::move(values));
            return true;
        });
        view_.expose("set_remember_preferred_port", [this](bool enabled) {
            auto values = controller_.snapshot().preferences;
            values.remember_preferred_port = enabled;
            controller_.set_preferences(std::move(values));
        });
        view_.expose("set_show_bluetooth_ports", [this](bool enabled) {
            controller_.set_show_bluetooth_ports(enabled);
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
        view_.expose("copy_frame_log", [this] { return native_.copy_to_clipboard(controller_.frame_log().copy_text()); });
        view_.expose("copy_frame_hex", [this](const std::string& hex) {
            // Copy the displayed bytes even if the live log has since rolled over.
            return hex.find_first_not_of("0123456789ABCDEF ") == std::string::npos && native_.copy_to_clipboard(hex);
        });
        view_.expose("clear_frame_log", [this] { controller_.clear_frame_log(); });
        view_.expose("start_window_drag", [this] { dispatch_([this] { window_->start_drag(); }); });
        view_.expose("minimize_window", [this] { dispatch_([this] { native_.minimize(); }); });
        view_.expose("close_app", [this] { dispatch_([this] { window_->close(); }); });
        view_.expose("open_external_url", [this](const std::string& url) { return native_.open_external_url(url); });
    }

    saucer::application& app_;
    const HostOptions& options_;
    int& exit_code_;
    std::filesystem::path preferences_path_;
    std::string preferences_error_;
    std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
    UiDispatcher dispatch_;
    AsioScheduler scheduler_;
    const Milliseconds clock_offset_ = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count() - scheduler_.now_ms();
    std::shared_ptr<ISerialTransport> transport_;
    TtsController controller_;
    std::shared_ptr<saucer::window> window_;
    platform::WindowHost native_;
    saucer::smartview view_;
    IScheduler::Ticket watchdog_ = 0;
    CloseState close_state_ = CloseState::Open;
    bool ready_ = false;
    bool dark_ = false;
    bool refresh_queued_ = false;
    bool state_push_queued_ = false;
    FrameSubscription frame_subscription_;
    PortScanRequest port_scan_;
    std::optional<PortScanner> port_scanner_;
    std::optional<PreferencesWriter> preferences_writer_;
};

}

int run_host(const HostOptions& options)
{
    const auto id = options.smoke_test
        ? "cn.ydich.tts.preview.p" + platform::process_id()
        : "cn.ydich.tts";
    auto app = require(saucer::application::create({.id = id}));
    int exit_code = options.smoke_test ? 1 : 0;
    app.run([&](saucer::application* running) -> coco::stray {
        std::unique_ptr<Host> host;
        try {
            host = std::make_unique<Host>(*running, options, exit_code);
        } catch (const std::exception& error) {
            std::fprintf(stderr, "%s\n", error.what());
            exit_code = 1;
            running->quit();
        }
        co_await running->finish();
    });
    return exit_code;
}

}
