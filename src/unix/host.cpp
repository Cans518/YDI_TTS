#include "window.hpp"
#include "serial.hpp"
#include "app/bridge_state.hpp"
#include <glaze/json/json_ptr.hpp>
#include <glaze/json/read.hpp>
#include <charconv>
#include <chrono>
#include <map>
#include <cstdio>
#include <cstdlib>

namespace desktop {
using namespace ydi;
using namespace ydi::app;
using namespace std::chrono;

class Scheduler final : public IScheduler {
    Ticket next = 0;
    std::map<Ticket, std::pair<Milliseconds, Task>> tasks;
public:
    Milliseconds now_ms() const noexcept override
    {
        return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    }
    Ticket schedule_after(Milliseconds delay, Task task) override
    {
        tasks[++next] = {now_ms() + delay, std::move(task)};
        return next;
    }
    void cancel(Ticket id) noexcept override { tasks.erase(id); }
    auto earliest() const
    {
        return std::ranges::min_element(tasks, {}, [](const auto& entry) { return entry.second.first; });
    }
    std::optional<Milliseconds> next_deadline_ms() const
    {
        const auto it = earliest();
        if (it == tasks.end()) return std::nullopt;
        return it->second.first;
    }
    void run()
    {
        while (true) {
            const auto it = earliest();
            if (it == tasks.end() || it->second.first > now_ms()) break;
            auto task = std::move(tasks.extract(it).mapped().second);
            task();
        }
    }
};

static Scheduler scheduler;
static std::shared_ptr<Serial> serial;
static std::unique_ptr<TtsController> controller;
static bool ready, smoke, systemDark;
static int process_exit_code = EXIT_SUCCESS;
static IScheduler::Ticket startup_watchdog;
static std::string warning;
static FrameSubscription frame_subscription;
static std::optional<PreferencesWriter> preferences_writer;
static auto offset = duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count() - scheduler.now_ms();

static std::string snapshot()
{
    auto state = controller->snapshot();
    auto theme = state.preferences.theme;
    bool dark = theme == Theme::Dark || (theme == Theme::System && systemDark);
    return serialize_state(state, dark, smoke, false, offset, warning).str;
}

static std::string frames() { return serialize_frames(controller->frame_log()).str; }

static void push()
{
    if (ready)
        eval("window.__YDI_ON_STATE__?.(" + snapshot() + ")");
}

static void finish_turn()
{
    scheduler.run();
    serial->notify_buffered();
    if (ready && frame_subscription.changed(controller->frame_log()))
        eval("window.__YDI_ON_FRAMES__?.(" + frames() + ")");
    update_event_sources();
}

void init(int argc, char** argv)
{
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--smoke-test") {
            smoke = true;
            process_exit_code = EXIT_FAILURE;
        }
        else if (arg == "--version") {
            std::puts(YDI_VERSION);
            std::exit(0);
        } else if (!arg.starts_with("-psn_")) {
            std::fprintf(stderr, "Unknown argument: %s\n", argv[i]);
            std::exit(2);
        }
    }
    const auto home = getenv("HOME");
    auto path = home ? std::filesystem::path(home) / ".ydi-tts/preferences.json" : std::filesystem::path{};
    UiPreferences prefs;
    serial = std::make_shared<Serial>();
    if (!smoke && !path.empty()) {
        auto loaded = load_preferences(path);
        if (loaded) prefs = std::move(*loaded);
        else if (loaded.error() == PreferencesLoadError::Corrupted)
            warning = "偏好配置文件异常，已自动保留原文件并使用默认设置。";
    }
    if (!smoke) {
        preferences_writer.emplace(path, prefs, [] {
            post([] {
                if (!preferences_writer) return;
                if (const auto status = preferences_writer->status()) {
                    const std::string_view message = *status == PreferencesUpdate::Saved ? ""
                        : "偏好设置保存失败，请检查目录权限或磁盘剩余空间。";
                    if (warning != message) {
                        warning = message;
                        push();
                    }
                }
            });
        });
    }
    controller = std::make_unique<TtsController>(serial, scheduler, prefs,
        [](UiState state) {
            if (preferences_writer)
                preferences_writer->submit(state.preferences);
            push();
        }, [](bool bluetooth) { return Serial::enumerate(bluetooth); });
    controller->refresh_ports();
    if (prefs.always_on_top) action("pin", "1");
    startup_watchdog = scheduler.schedule_after(20000, [] {
        std::fputs("WebView UI startup timed out\n", stderr);
        std::exit(smoke ? 2 : EXIT_FAILURE);
    });
}

SerialWatch serial_watch()
{
    if (!serial) return {};
    return {serial->fd(), serial->generation(), serial->wants_write()};
}

std::int64_t monotonic_now_ms() { return scheduler.now_ms(); }
std::optional<std::int64_t> next_deadline_ms() { return scheduler.next_deadline_ms(); }
int exit_code() { return process_exit_code; }

void serial_io()
{
    serial->tick();
    finish_turn();
}

void serial_watch_failed(std::string reason)
{
    serial->report_error(std::move(reason));
}

void timer_due()
{
    finish_turn();
}

void refresh_ports()
{
    controller->refresh_ports();
    finish_turn();
}

void shutdown()
{
    ready = false;
    if (preferences_writer) {
        preferences_writer->flush();
        preferences_writer.reset();
    }
}

struct Request {
    int id;
    std::string method, text;
    int value, second;
    bool dark;
};

static bool call(const Request& r)
{
    auto& c = *controller;
    auto& m = r.method;
    if (m == "ui_ready") {
        scheduler.cancel(startup_watchdog);
        ready = true;
        push();
        if (smoke) {
            process_exit_code = EXIT_SUCCESS;
            action("close_app", "");
        }
    } else if (m == "ui_failed") {
        std::fprintf(stderr, "%s\n", r.text.c_str());
        std::exit(1);
    } else if (m == "select_port") return c.select_port(r.text);
    else if (m == "toggle_port") {
        if (!c.snapshot().connected()) return c.open_port();
        c.close_port();
        c.refresh_ports();
    } else if (m == "set_text") c.set_text(r.text);
    else if (m == "send_speech") return c.send_speech();
    else if (m == "test_connection") return c.test_connection();
    else if (m == "set_volume_level") c.set_volume_level(r.value);
    else if (m == "apply_volume") return c.apply_volume();
    else if (m == "set_speed_level") c.set_speed_level(r.value);
    else if (m == "apply_speed") return c.apply_speed();
    else if (m == "set_sound_selection") return c.set_sound_selection({r.value, r.second});
    else if (m == "reset_sound_selection") c.reset_sound_selection();
    else if (m == "apply_sound") return c.apply_sound();
    else if (m == "read_configuration") return c.read_configuration();
    else if (m == "set_show_bluetooth_ports") c.set_show_bluetooth_ports(r.value);
    else if (m == "add_quick_phrase") return c.add_quick_phrase(r.text);
    else if (m == "clear_recent_history") c.clear_recent_history();
    else if (m == "clear_frame_log") c.clear_frame_log();
    else if (m == "copy_frame_log") action("copy", c.frame_log().copy_text());
    else if (m == "copy_frame_hex") action("copy", r.text);
    else if (m == "system_theme") push();
    else if (m == "open_external_url") {
        if (r.text != "https://b23.tv/CDQRwvy" && r.text != "https://ydich.cn/"
            && r.text != "https://e.tb.cn/h.jRnbds15GKTB5Bl?tk=wADl61XJYpV") return false;
        action(m, r.text);
    } else if (m == "minimize_window" || m == "start_window_drag" || m == "close_app") action(m, "");
    else if (m == "set_always_on_top" || m == "set_theme" || m == "set_remember_preferred_port" || m == "remove_quick_phrase") {
        auto prefs = c.snapshot().preferences;
        if (m == "set_always_on_top") {
            prefs.always_on_top = r.value;
            action("pin", r.value ? "1" : "0");
        } else if (m == "set_theme") {
            if (r.text != "light" && r.text != "dark" && r.text != "system") return false;
            prefs.theme = r.text == "dark" ? Theme::Dark : r.text == "system" ? Theme::System : Theme::Light;
        } else if (m == "set_remember_preferred_port") prefs.remember_preferred_port = r.value;
        else {
            if (!std::erase(prefs.quick_phrases, r.text)) return false;
        }
        c.set_preferences(std::move(prefs));
    } else return false;
    return true;
}

void message(std::string json)
{
    Request r{};
    constexpr auto options = glz::opts_validate{glz::opts{.error_on_missing_keys = true}};
    if (glz::read<options>(r, json)) {
        if (smoke) std::fprintf(stderr, "Malformed RPC: %s\n", json.c_str());
        if (auto id = glz::get_view_json<"/id">(json)) {
            const auto end = id->data() + id->size();
            int value;
            const auto [ptr, ec] = std::from_chars(id->data(), end, value);
            if (ec == std::errc{} && ptr == end)
                eval("window.ydiReject(" + std::to_string(value) + ",\"Malformed RPC request\")");
        }
        return;
    }
    if (smoke) std::fprintf(stderr, "RPC %s\n", r.method.c_str());
    systemDark = r.dark;
    if (r.method == "refresh_ports") controller->refresh_ports();
    std::string result;
    if (r.method == "get_initial_state" || r.method == "refresh_ports") result = snapshot();
    else if (r.method == "get_frame_log") result = frames();
    else if (r.method == "set_frame_log_visible") {
        frame_subscription.set_visible(r.value != 0, controller->frame_log());
        result = r.value ? frames() : "null";
    }
    else result = call(r) ? "true" : "false";
    eval("window.ydiReply(" + std::to_string(r.id) + "," + result + ")");
    finish_turn();
}
}
