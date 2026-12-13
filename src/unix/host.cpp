#include "window.hpp"
#include "serial.hpp"
#include "app/bridge_state.hpp"
#include "app/mock_transport.hpp"
#include <glaze/json/read.hpp>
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
    void run()
    {
        const auto now = now_ms();
        while (true) {
            auto it = std::ranges::find_if(tasks, [now](auto& t) { return t.second.first <= now; });
            if (it == tasks.end()) break;
            auto task = std::move(it->second.second);
            tasks.erase(it);
            task();
        }
    }
};

static Scheduler scheduler;
static std::shared_ptr<Serial> serial;
static std::unique_ptr<TtsController> controller;
static bool ready, smoke, systemDark;
static std::string warning;
static auto offset = duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count() - scheduler.now_ms();

static std::string snapshot()
{
    auto state = controller->snapshot();
    auto theme = state.preferences.theme;
    bool dark = theme == Theme::Dark || (theme == Theme::System && systemDark);
    return serialize_state(state, dark, "", false, false, offset, warning).str;
}

static std::string frames() { return serialize_frames(controller->frame_log()).str; }

static void push()
{
    if (ready)
        eval("window.__YDI_ON_STATE__?.(" + snapshot() + ");window.__YDI_ON_FRAMES__?.(" + frames() + ")");
}

void init(int argc, char** argv)
{
    bool mock = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--smoke-test") smoke = true;
        if (std::string_view(argv[i]) == "--mock") mock = true;
    }
    mock |= smoke;
    auto path = std::filesystem::path(getenv("HOME") ? getenv("HOME") : ".") / ".ydi-tts/preferences.json";
    UiPreferences prefs;
    std::shared_ptr<ISerialTransport> transport;
    if (mock) transport = std::make_shared<MockTransport>(scheduler);
    else {
        serial = std::make_shared<Serial>();
        transport = serial;
        prefs = load_preferences(path).value_or(UiPreferences{});
    }
    controller = std::make_unique<TtsController>(transport, scheduler, prefs,
        [path, mock, prefs](UiState state) mutable {
            if (!mock && prefs != state.preferences) {
                auto status = update_preferences(path, prefs, state.preferences);
                warning = status == PreferencesUpdate::Saved ? "" : "偏好设置保存失败";
                if (warning.empty()) prefs = state.preferences;
            }
            push();
        }, mock ? MockTransport::enumerate_ports : Serial::enumerate);
    controller->refresh_ports();
    if (prefs.always_on_top) action("pin", "1");
    if (smoke) scheduler.schedule_after(30000, [] { std::exit(2); });
}

void tick()
{
    if (serial) serial->tick();
    scheduler.run();
    static Milliseconds refresh = 0;
    if (serial && scheduler.now_ms() >= refresh) {
        refresh = scheduler.now_ms() + 1500;
        controller->refresh_ports();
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
    auto prefs = c.snapshot().preferences;
    if (m == "ui_ready") {
        ready = true;
        push();
        if (smoke) {
            c.set_text("中文");
            if (!c.open_port() || !c.send_speech()) std::exit(3);
            scheduler.schedule_after(3000, [] {
                auto s = controller->snapshot();
                std::exit(s.connected() && !s.busy() && !s.preferences.recent_history.empty() ? 0 : 4);
            });
        }
    } else if (m == "ui_failed") {
        std::fprintf(stderr, "%s\n", r.text.c_str());
        std::exit(1);
    } else if (m == "select_port") return c.select_port(r.text);
    else if (m == "toggle_port") {
        if (!c.snapshot().connected()) return c.open_port();
        c.close_port();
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
    else if (m == "add_quick_phrase") return c.add_quick_phrase(r.text) && warning.empty();
    else if (m == "clear_recent_history") c.clear_recent_history();
    else if (m == "clear_frame_log") { c.clear_frame_log(); push(); }
    else if (m == "copy_frame_log") action("copy", c.frame_log().copy_text());
    else if (m == "copy_frame_hex") action("copy", r.text);
    else if (m == "system_theme") push();
    else if (m == "open_external_url") {
        if (r.text != "https://b23.tv/CDQRwvy" && r.text != "https://ydich.cn/"
            && r.text != "https://e.tb.cn/h.jRnbds15GKTB5Bl?tk=wADl61XJYpV") return false;
        action(m, r.text);
    } else if (m == "minimize_window" || m == "start_window_drag" || m == "close_app") action(m, "");
    else {
        if (m == "set_always_on_top") {
            prefs.always_on_top = r.value;
            action("pin", r.value ? "1" : "0");
        } else if (m == "set_theme") {
            prefs.theme = r.text == "dark" ? Theme::Dark : r.text == "system" ? Theme::System : Theme::Light;
        } else if (m == "set_remember_preferred_port") prefs.remember_preferred_port = r.value;
        else if (m == "remove_quick_phrase") {
            if (!std::erase(prefs.quick_phrases, r.text)) return false;
        } else return false;
        c.set_preferences(std::move(prefs));
        return warning.empty();
    }
    return true;
}

void message(std::string json)
{
    Request r{};
    if (glz::read_json(r, json)) {
        if (smoke) std::fprintf(stderr, "Malformed RPC: %s\n", json.c_str());
        return;
    }
    if (smoke) std::fprintf(stderr, "RPC %s\n", r.method.c_str());
    systemDark = r.dark;
    if (r.method == "refresh_ports") controller->refresh_ports();
    std::string result;
    if (r.method == "get_initial_state" || r.method == "refresh_ports") result = snapshot();
    else if (r.method == "get_frame_log") result = frames();
    else result = call(r) ? "true" : "false";
    eval("window.ydiReply(" + std::to_string(r.id) + "," + result + ")");
}
}
