#include "app/saucer_host.hpp"

#include "app/bridge_state.hpp"
#include "app/mock_transport.hpp"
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
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace ydi::app {
namespace {

constexpr auto PortPollMs = 1500;
constexpr auto DemoPort = "COM7";
constexpr auto DefaultText = "这是一段测试文本，用于测试语音合成效果。";
constexpr auto MockTitle = "长风 TTS · 模块调试工具（无硬件测试版）";
constexpr auto MockNotice = "无硬件测试模式 · 选择虚拟串口即可体验全部功能";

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
    std::deque<ReceiveBatch> read_available() override { return std::exchange(received_, {}); }
    std::string error_message() const override { return "演示端口未连接"; }

    std::ptrdiff_t write(ByteView frame, WriteId id) override
    {
        if (!open_)
            return -1;
        Bytes reply = "\x4f";
        if (frame == read_configuration_frame())
            reply.assign("\x5f\xa8\x03\x11\x08\x09\x39\x01\x01\x02\x00\x00\x00\x00\x00\x00\x00\x01", 18);
        const bool speech = frame.size() > 5 && frame[3] == '\x01' && frame[5] != '[';
        const auto delay = wait_ && speech ? 12000 : 15;
        scheduler_.cancel(reply_);
        reply_ = scheduler_.schedule_after(delay, [this, id, reply = std::move(reply), handler = event_handler()] {
            received_.push_back({id, reply});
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
    std::deque<ReceiveBatch> received_;
};

template<class T>
T require(saucer::result<T> result)
{
    if (!result)
        throw std::runtime_error(result.error().message());
    return std::move(*result);
}

constexpr auto CorruptPreferences = "偏好文件损坏或不可读取，已保留原文件。";
constexpr auto UnsavedPreferences = "无法保存偏好，请检查收藏容量、应用数据目录权限或磁盘空间。";

UiPreferences initial_preferences(const std::filesystem::path& path, std::string_view demo, std::string& error)
{
    UiPreferences values;
    if (!path.empty()) {
        auto loaded = load_preferences(path);
        if (loaded)
            values = std::move(*loaded);
        else if (loaded.error() == PreferencesLoadError::Corrupted)
            error = CorruptPreferences;
    }
    if (demo.starts_with("dark-"))
        values.theme = Theme::Dark;
    if (demo == "context-menu")
        values.remember_preferred_port = true;
    if (demo == "phrases-popover") {
        values.quick_phrases = {"请注意，设备即将启动。", "系统自检完成，可以开始作业。"};
        values.record_speech("欢迎使用长风语音模块，当前串口连接正常。");
    }
    return values;
}

bool resolve_dark(Theme theme)
{
    return theme == Theme::Dark || (theme == Theme::System && win32::is_system_dark_mode());
}

HRESULT save_png(IStream& capture, const std::filesystem::path& path)
{
    STATSTG info{};
    auto result = capture.Stat(&info, STATFLAG_NONAME);
    if (FAILED(result) || info.cbSize.QuadPart == 0)
        return FAILED(result) ? result : E_FAIL;
    result = capture.Seek({}, STREAM_SEEK_SET, nullptr);
    if (FAILED(result))
        return result;

    Microsoft::WRL::ComPtr<IStream> output;
    result = SHCreateStreamOnFileEx(path.c_str(), STGM_WRITE | STGM_CREATE | STGM_SHARE_EXCLUSIVE,
                                    FILE_ATTRIBUTE_NORMAL, TRUE, nullptr, &output);
    if (FAILED(result))
        return result;
    ULARGE_INTEGER written{};
    result = capture.CopyTo(output.Get(), info.cbSize, nullptr, &written);
    if (FAILED(result) || written.QuadPart != info.cbSize.QuadPart)
        return FAILED(result) ? result : STG_E_WRITEFAULT;
    return output->Commit(STGC_DEFAULT);
}

class Host {
public:
    Host(saucer::application& app, const HostOptions& options, int& exit_code)
        : app_(app), options_(options), exit_code_(exit_code),
          preferences_path_(uses_virtual_ports() ? std::filesystem::path{} : win32::default_preferences_path()),
          observed_preferences_(initial_preferences(preferences_path_, options_.demo_state, preferences_error_)),
          saved_preferences_(observed_preferences_),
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
          controller_(transport_, scheduler_, saved_preferences_, {}, [this](bool include_bluetooth) {
              if (demo_mode())
                  return std::vector<PortInfo>{{DemoPort, "长风 TTS 测试设备"}};
              if (mock_mode())
                  return MockTransport::enumerate_ports(include_bluetooth);
              return win32::enumerate_serial_ports(include_bluetooth);
          }),
          window_(require(saucer::window::create(std::addressof(app)))),
          native_(configure_window()),
          view_(require(saucer::smartview::create({.window = window_, .persistent_cookies = !uses_virtual_ports(),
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
        controller_.set_text(DefaultText);
        refresh_ports();
        schedule_poll();

        view_.embed(saucer::embedded::all());
        view_.serve("/index.html");
        watchdog_ = scheduler_.schedule_after(10000, [this] {
            std::fputs("WebView initialization or screenshot timed out.\n", stderr);
            exit_code_ = 1;
            window_->close();
        });
        native_.set_device_changed([this] { queue_port_refresh(); });
    }

    ~Host()
    {
        native_.set_device_changed({});
        lifetime_.reset();
    }

private:
    bool mock_mode() const { return options_.mock_mode && options_.demo_state.empty(); }
    bool demo_mode() const { return !mock_mode() && (options_.smoke_test || !options_.demo_state.empty()); }
    bool uses_virtual_ports() const { return mock_mode() || demo_mode(); }

    std::shared_ptr<ISerialTransport> make_transport()
    {
        if (demo_mode())
            return std::make_shared<DemoTransport>(scheduler_, options_.demo_state == "speech-wait");
        if (mock_mode())
            return std::make_shared<MockTransport>(scheduler_);
        return std::make_shared<win32::SerialPort>(dispatch_);
    }

    saucer::color background() const
    {
        return dark_ ? saucer::color{19, 27, 23, 255} : saucer::color{255, 254, 250, 255};
    }

    HWND configure_window()
    {
        window_->set_title(mock_mode() ? MockTitle : Title);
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
        if (mock_mode() && state.notice == UiState::InitialNotice)
            state.notice = MockNotice;
        return serialize_state(state, dark_, options_.demo_state, options_.smoke_test,
                               options_.smoke_test || !options_.screenshot.empty(), clock_offset_, preferences_error_);
    }

    const char* update_saved_preferences(const UiPreferences& before, const UiPreferences& after)
    {
        switch (update_preferences(preferences_path_, before, after)) {
        case PreferencesUpdate::Saved: return "";
        case PreferencesUpdate::Corrupted: return CorruptPreferences;
        case PreferencesUpdate::Failed: return UnsavedPreferences;
        }
        return UnsavedPreferences;
    }

    void persist(const UiPreferences& values)
    {
        if (values == observed_preferences_ || uses_virtual_ports())
            return;
        observed_preferences_ = values;
        preferences_error_ = update_saved_preferences(saved_preferences_, values);
        if (preferences_error_.empty())
            saved_preferences_ = values;
    }

    void persist_position()
    {
        if (uses_virtual_ports())
            return;
        if (const auto pos = native_.position()) {
            const auto& before = saved_preferences_;
            auto values = before;
            values.window_x = pos->x;
            values.window_y = pos->y;
            if (values == before)
                return;
            const std::string_view error = update_saved_preferences(before, values);
            if (!error.empty() && error != preferences_error_)
                MessageBoxW(window_->native().hwnd, win32::detail::widen(error).c_str(), L"长风 TTS",
                            MB_OK | MB_ICONWARNING);
        }
    }

    void refresh_ports()
    {
        controller_.refresh_ports();

        const auto dark = resolve_dark(controller_.snapshot().preferences.theme);
        if (dark != dark_) {
            dark_ = dark;
            view_.set_background(background());
            queue_state_push();
        }
    }

    void queue_port_refresh()
    {
        if (!uses_virtual_ports() && !std::exchange(refresh_queued_, true)) {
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
        if (log.revision() == last_frame_revision_)
            return;
        last_frame_revision_ = log.revision();
        view_.execute("window.__YDI_ON_FRAMES__?.({})", serialize_frames(log));
    }

    void ready()
    {
        if (std::exchange(ready_, true))
            return;

        window_->show();
        queue_state_push();
        if (!options_.screenshot.empty()) {
            // The waiting demo includes the first one-second tick in the captured frame.
            scheduler_.schedule_after(options_.demo_state == "speech-wait" ? 1200 : 450,
                                      [this] { capture_screenshot(); });
        } else if (options_.smoke_test) {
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

    void capture_screenshot()
    {
        Microsoft::WRL::ComPtr<IStream> capture;
        auto result = CreateStreamOnHGlobal(nullptr, TRUE, &capture);
        if (SUCCEEDED(result)) {
            const auto callback = Microsoft::WRL::Callback<ICoreWebView2CapturePreviewCompletedHandler>(
                [this, life = std::weak_ptr(lifetime_), capture](HRESULT status) {
                    if (!life.expired())
                        dispatch_([this, capture, status] {
                            finish_capture(SUCCEEDED(status) ? save_png(*capture.Get(), options_.screenshot) : status);
                        });
                    return S_OK;
                });
            result = view_.native().webview->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG,
                                                           capture.Get(), callback.Get());
        }
        if (FAILED(result))
            finish_capture(result);
    }

    void finish_capture(HRESULT result)
    {
        if (FAILED(result))
            std::fprintf(stderr, "Screenshot failed (HRESULT 0x%08lX).\n", static_cast<unsigned long>(result));
        exit_code_ = FAILED(result) ? 1 : 0;
        window_->close();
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

    void setup_demo()
    {
        const auto& demo = options_.demo_state;
        if (demo.empty() || demo == "ready" || demo == "context-menu" || demo == "phrases-popover")
            return;
        controller_.open_port();
        if (demo == "read-config")
            controller_.read_configuration();
        else if (demo == "speech-wait")
            controller_.send_speech();
        else if (demo == "frame-drawer")
            controller_.test_connection();
        else if (demo.ends_with("sound-drawer")) {
            controller_.set_sound_selection({VoiceIds[1], 4});
            controller_.apply_sound();
        } else {
            controller_.set_volume_level(3);
            controller_.apply_volume();
        }
    }

    void expose_rpc()
    {
        view_.expose("ui_ready", [this] { ready(); });
        view_.expose("ui_failed", [this](const std::string& message) {
            std::fprintf(stderr, "WebView UI: %s\n", message.c_str());
            exit_code_ = 1;
            if (options_.smoke_test || !options_.screenshot.empty())
                dispatch_([this] { window_->close(); });
            else
                window_->show();
        });
        view_.expose("get_initial_state", [this] {
            if (!std::exchange(initial_state_requested_, true))
                setup_demo();
            return snapshot();
        });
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
        view_.expose("set_show_bluetooth_ports", [this](bool enabled) {
            controller_.set_show_bluetooth_ports(enabled);
        });
        view_.expose("add_quick_phrase", [this](std::string text) {
            return controller_.add_quick_phrase(std::move(text)) && preferences_error_.empty();
        });
        view_.expose("remove_quick_phrase", [this](const std::string& text) {
            auto values = controller_.snapshot().preferences;
            if (!std::erase(values.quick_phrases, text))
                return false;
            controller_.set_preferences(std::move(values));
            return preferences_error_.empty();
        });
        view_.expose("clear_recent_history", [this] { controller_.clear_recent_history(); });
        view_.expose("get_frame_log", [this] { return serialize_frames(controller_.frame_log()); });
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
    UiPreferences observed_preferences_;
    UiPreferences saved_preferences_;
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
    bool initial_state_requested_ = false;
    bool dark_ = false;
    bool refresh_queued_ = false;
    bool state_push_queued_ = false;
    std::uint64_t last_frame_revision_ = 0;
};

}

int run_host(const HostOptions& options)
{
    const auto id = options.smoke_test || !options.demo_state.empty() || !options.screenshot.empty()
        ? "cn.ydich.tts.preview." + std::to_string(GetCurrentProcessId())
        : (options.mock_mode ? "cn.ydich.tts.mock" : "cn.ydich.tts");
    auto app = require(saucer::application::create({.id = id}));
    int exit_code = options.smoke_test || !options.screenshot.empty() ? 1 : 0;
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
