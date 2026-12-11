#pragma once

#include "core/tts_controller.hpp"

#include <glaze/core/common.hpp>

namespace ydi::app {

inline constexpr std::string_view Version = YDI_VERSION;
inline constexpr auto Title = "长风 TTS · 模块调试工具";

[[nodiscard]] glz::raw_json serialize_state(const UiState& state, bool dark, std::string_view demo_state,
    bool smoke_test, bool verify_layout, Milliseconds clock_offset, std::string_view preferences_error);
[[nodiscard]] glz::raw_json serialize_frames(const FrameLog& log);

}
