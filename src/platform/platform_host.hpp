#pragma once

#include "core/tts_controller.hpp"
#include "platform/ui_dispatcher.hpp"

#include <saucer/stash/stash.hpp>

namespace saucer {
struct webview;
struct window;
}

namespace ydi::platform {

std::filesystem::path default_preferences_path();
bool is_system_dark_mode();
std::string process_id();
std::shared_ptr<ISerialTransport> make_serial_port(const UiDispatcher& dispatch);
std::optional<std::vector<PortInfo>> enumerate_serial_ports(bool include_bluetooth);

class WindowHost {
public:
    static constexpr int Width = 560;
    static constexpr int Height = 274;
    struct Position { int x; int y; };

    explicit WindowHost(saucer::window& window);
    ~WindowHost();

    void configure_view(saucer::webview& view, const UiDispatcher& dispatch);
    void apply_icon(const saucer::stash& data);
    [[nodiscard]] bool has_fixed_size() const;
    [[nodiscard]] std::optional<Position> position() const;
    void restore_position(Position requested);
    [[nodiscard]] bool supports_always_on_top() const;
    void set_always_on_top(bool enabled);
    void set_device_changed(std::function<void()> callback);
    void set_will_terminate(std::function<void()> callback);
    void minimize();
    // A true return defers closing until the callback runs.
    [[nodiscard]] bool defer_close_for_warning(std::string_view message, std::function<void()> acknowledged);
    bool copy_to_clipboard(const std::string& text);
    bool open_external_url(const std::string& url);

private:
    saucer::window& window_;
    struct Native;
    std::unique_ptr<Native> native_;
};

}
