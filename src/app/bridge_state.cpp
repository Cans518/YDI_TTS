#include "app/bridge_state.hpp"

#include <glaze/json/write.hpp>

#include <algorithm>
#include <stdexcept>

namespace ydi::app {

struct AppInfo {
    std::string_view version, title;
    bool smoke_test, verify_layout, supports_always_on_top;
};

struct Level {
    int pending;
    std::optional<int> confirmed_level;
    std::string_view badge;
};

struct Preferences {
    std::string_view theme;
    bool always_on_top, remember_preferred_port, show_bluetooth_ports;
    std::string_view preferred_port;
    std::optional<int> window_x, window_y;
    std::vector<std::string> quick_phrases;
    std::size_t quick_phrase_limit;
    std::vector<std::string> recent_history;
};

struct Voice {
    int id;
    std::string label;
    bool built_in;
};

struct Wait {
    int budget_ms;
    Milliseconds elapsed_ms;
    std::string detail;
};

struct State {
    AppInfo app;
    std::string_view resolved_theme;
    Milliseconds clock_offset_ms;
    std::vector<PortInfo> ports;
    std::string_view selected_port, connected_port, hotplug_notice;
    std::optional<Milliseconds> last_module_response_ms;
    std::uint64_t focus_text_request;
    std::string_view text, text_error;
    std::size_t encoded_bytes;
    std::string_view tone, notice;
    bool validation_notice;
    std::string_view operation;
    std::optional<Wait> speech_wait;
    Configuration confirmed;
    SoundSelection confirmed_sound;
    std::optional<Configuration> submitted;
    Level volume, speed;
    SoundSelection pending_sound;
    Preferences preferences;
    std::vector<Voice> voices;
    bool connected, busy, can_open, can_operate, can_send;
    std::string_view send_label;
    std::string byte_count_label;
    std::string_view connection_detail, preferences_error;
};

struct Frame {
    std::uint64_t id;
    Milliseconds timestamp_ms;
    std::string_view direction;
    std::string hex;
};

struct Frames {
    std::uint64_t revision;
    std::vector<Frame> entries;
};

namespace {

glz::raw_json encode(const auto& data)
{
    struct WriteOptions : glz::opts {
        bool escape_control_characters = true;
    };
    auto json = glz::write<WriteOptions{glz::opts{.skip_null_members = false}}>(data);
    if (!json)
        throw std::runtime_error("Could not serialize WebView state");
    return {std::move(*json)};
}

Level level(const ParameterLevel& value)
{
    constexpr std::string_view badges[]{"none", "applied", "read"};
    return {value.pending, value.confirmed_level, badges[static_cast<unsigned>(value.visible_badge())]};
}

Preferences preferences(const UiPreferences& values)
{
    constexpr std::string_view themes[]{"light", "dark", "system"};
    return {themes[static_cast<unsigned>(values.theme)], values.always_on_top, values.remember_preferred_port,
            values.show_bluetooth_ports, values.preferred_port, values.window_x, values.window_y, values.quick_phrases,
            UiPreferences::QuickPhraseLimit, values.recent_history};
}

std::vector<Voice> voices(const UiState& state)
{
    std::vector<Voice> result;
    for (const int id : VoiceIds)
        result.push_back({id, voice_id_label(id), true});
    const auto unknown = state.confirmed.voice_id;
    if (std::ranges::find(VoiceIds, unknown) == VoiceIds.end())
        result.push_back({unknown, voice_id_label(unknown), false});
    return result;
}

}

glz::raw_json serialize_state(const UiState& state, bool dark, bool smoke_test,
    bool verify_layout, bool supports_always_on_top, Milliseconds clock_offset, std::string_view preferences_error)
{
    std::optional<Wait> speech_wait;
    if (const auto& wait = state.speech_wait)
        speech_wait = Wait{wait->budget_ms, wait->elapsed_ms, wait->detail()};

    constexpr std::string_view text_errors[]{"none", "empty", "unsupported", "too_long"};
    constexpr std::string_view tones[]{"info", "busy", "success", "error"};
    constexpr std::string_view operations[]{"none", "speech", "test", "volume", "speed", "sound", "read_configuration"};

    return encode(State{
        .app = {Version, Title, smoke_test, verify_layout, supports_always_on_top},
        .resolved_theme = dark ? "dark" : "light",
        .clock_offset_ms = clock_offset,
        .ports = state.ports,
        .selected_port = state.selected_port,
        .connected_port = state.connected_port,
        .hotplug_notice = state.hotplug_notice,
        .last_module_response_ms = state.last_module_response_ms,
        .focus_text_request = state.focus_text_request,
        .text = state.text,
        .text_error = text_errors[static_cast<unsigned>(state.text_error)],
        .encoded_bytes = state.encoded_bytes,
        .tone = tones[static_cast<unsigned>(state.tone)],
        .notice = state.notice,
        .validation_notice = state.validation_notice,
        .operation = operations[static_cast<unsigned>(state.operation)],
        .speech_wait = std::move(speech_wait),
        .confirmed = state.confirmed,
        .confirmed_sound = {state.confirmed.voice_id, nearest_level(state.confirmed.pitch, PitchValues)},
        .submitted = state.submitted,
        .volume = level(state.volume),
        .speed = level(state.speed),
        .pending_sound = state.pending_sound,
        .preferences = preferences(state.preferences),
        .voices = voices(state),
        .connected = state.connected(),
        .busy = state.busy(),
        .can_open = state.can_open(),
        .can_operate = state.can_operate(),
        .can_send = state.can_send(),
        .send_label = state.send_label(),
        .byte_count_label = state.byte_count_label(),
        .connection_detail = state.connection_detail(),
        .preferences_error = preferences_error
    });
}

glz::raw_json serialize_frames(const FrameLog& log)
{
    Frames frames{log.revision(), {}};
    frames.entries.reserve(log.entries().size());
    for (const auto& frame : log.entries())
        frames.entries.push_back({frame.id, frame.timestamp_ms, frame.direction == FrameDirection::Tx ? "tx" : "rx",
                                  frame.hex()});
    return encode(frames);
}

}
