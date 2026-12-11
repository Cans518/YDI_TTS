#include "app/bridge_state.hpp"

#include <algorithm>

namespace ydi::app {
namespace {

using Object = Json::object_t;
using Array = Json::array_t;

Json configuration(const Configuration& config)
{
    return Object{{"volume", config.volume}, {"speed", config.speed},
                  {"pitch", config.pitch}, {"voice_id", config.voice_id}};
}

Json level(const ParameterLevel& value)
{
    constexpr std::string_view badges[]{"none", "applied", "read"};
    return Object{{"pending", value.pending},
                  {"confirmed_level", value.confirmed_level ? Json(*value.confirmed_level) : Json{}},
                  {"badge", badges[static_cast<unsigned>(value.visible_badge())]}};
}

Array strings(const std::vector<std::string>& values)
{
    return Array(values.begin(), values.end());
}

Json preferences(const UiPreferences& values)
{
    constexpr std::string_view themes[]{"light", "dark", "system"};
    return Object{
        {"theme", themes[static_cast<unsigned>(values.theme)]},
        {"always_on_top", values.always_on_top},
        {"remember_preferred_port", values.remember_preferred_port},
        {"preferred_port", values.preferred_port},
        {"window_x", values.window_x ? Json(*values.window_x) : Json{}},
        {"window_y", values.window_y ? Json(*values.window_y) : Json{}},
        {"quick_phrases", strings(values.quick_phrases)},
        {"quick_phrase_limit", UiPreferences::QuickPhraseLimit},
        {"recent_history", strings(values.recent_history)}
    };
}

Array voices(const UiState& state)
{
    Array result;
    for (const int id : VoiceIds)
        result.emplace_back(Object{{"id", id}, {"label", voice_id_label(id)}, {"built_in", true}});
    const auto unknown = state.confirmed.voice_id;
    if (std::ranges::find(VoiceIds, unknown) == VoiceIds.end())
        result.emplace_back(Object{{"id", unknown}, {"label", voice_id_label(unknown)}, {"built_in", false}});
    return result;
}

}

Json serialize_state(const UiState& state, bool dark, std::string_view demo_state, bool smoke_test,
                     Milliseconds clock_offset)
{
    Array ports;
    for (const auto& port : state.ports)
        ports.emplace_back(Object{{"name", port.name}, {"description", port.description}});

    Json speech_wait;
    if (const auto& wait = state.speech_wait)
        speech_wait = Object{{"budget_ms", wait->budget_ms}, {"elapsed_ms", wait->elapsed_ms}, {"detail", wait->detail()}};

    constexpr std::string_view text_errors[]{"none", "empty", "unsupported", "too_long"};
    constexpr std::string_view tones[]{"info", "busy", "success", "error"};
    constexpr std::string_view operations[]{"none", "speech", "test", "volume", "speed", "sound", "read_configuration"};

    return Object{
        {"app", Object{{"version", Version}, {"title", Title}, {"demo_state", demo_state}, {"smoke_test", smoke_test}}},
        {"resolved_theme", dark ? "dark" : "light"},
        {"clock_offset_ms", clock_offset},
        {"ports", std::move(ports)},
        {"selected_port", state.selected_port},
        {"connected_port", state.connected_port},
        {"hotplug_notice", state.hotplug_notice},
        {"last_module_response_ms", state.last_module_response_ms ? Json(*state.last_module_response_ms) : Json{}},
        {"focus_text_request", state.focus_text_request},
        {"text", state.text},
        {"text_error", text_errors[static_cast<unsigned>(state.text_error)]},
        {"encoded_bytes", state.encoded_bytes},
        {"tone", tones[static_cast<unsigned>(state.tone)]},
        {"notice", state.notice},
        {"validation_notice", state.validation_notice},
        {"operation", operations[static_cast<unsigned>(state.operation)]},
        {"speech_wait", std::move(speech_wait)},
        {"confirmed", configuration(state.confirmed)},
        {"confirmed_sound", Object{{"voice_id", state.confirmed.voice_id},
                                   {"pitch_level", nearest_level(state.confirmed.pitch, PitchValues)}}},
        {"submitted", state.submitted ? configuration(*state.submitted) : Json{}},
        {"volume", level(state.volume)},
        {"speed", level(state.speed)},
        {"pending_sound", Object{{"voice_id", state.pending_sound.voice_id}, {"pitch_level", state.pending_sound.pitch_level}}},
        {"preferences", preferences(state.preferences)},
        {"voices", voices(state)},
        {"connected", state.connected()},
        {"busy", state.busy()},
        {"can_open", state.can_open()},
        {"can_operate", state.can_operate()},
        {"can_send", state.can_send()},
        {"send_label", state.send_label()},
        {"byte_count_label", state.byte_count_label()},
        {"connection_detail", state.connection_detail()}
    };
}

Json serialize_frames(const FrameLog& log)
{
    Array entries;
    for (const auto& frame : log.entries())
        entries.emplace_back(Object{{"timestamp_ms", frame.timestamp_ms},
                                    {"direction", frame.direction == FrameDirection::Tx ? "tx" : "rx"},
                                    {"hex", frame.hex()}});
    return Object{{"entries", std::move(entries)}, {"copy_text", log.copy_text()}};
}

}
