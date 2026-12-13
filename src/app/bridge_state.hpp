#pragma once

#include "core/tts_controller.hpp"

#include <glaze/core/common.hpp>

namespace ydi::app {

inline constexpr std::string_view Version = YDI_VERSION;
inline constexpr auto Title = "长风 TTS · 串口语音调试工具";

[[nodiscard]] glz::raw_json serialize_state(const UiState& state, bool dark,
    bool smoke_test, bool verify_layout, bool supports_always_on_top, Milliseconds clock_offset,
    std::string_view preferences_error);
[[nodiscard]] glz::raw_json serialize_frames(const FrameLog& log);

class FrameSubscription {
public:
    void set_visible(bool visible, const FrameLog& log)
    {
        visible_ = visible;
        revision_ = log.revision();
    }
    [[nodiscard]] bool changed(const FrameLog& log)
    {
        return visible_ && std::exchange(revision_, log.revision()) != log.revision();
    }

private:
    bool visible_ = false;
    std::uint64_t revision_ = 0;
};

}
