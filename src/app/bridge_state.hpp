#pragma once

#include "core/tts_controller.hpp"

#include <glaze/json/generic.hpp>

namespace ydi::app {

using Json = glz::generic_u64;
inline constexpr std::string_view Version = YDI_VERSION;
inline constexpr auto Title = "长风 TTS · 模块调试工具";

[[nodiscard]] Json serialize_state(const UiState& state, bool dark, std::string_view demo_state, bool smoke_test,
                                   Milliseconds clock_offset);
[[nodiscard]] Json serialize_frames(const FrameLog& log);

}
