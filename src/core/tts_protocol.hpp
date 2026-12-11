#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace ydi {

using Bytes = std::string;
using ByteView = std::string_view;

inline constexpr auto MaxTextBytes = 500;
inline constexpr int NormalTimeoutMs = 1000;
inline constexpr int ReadConfigurationTimeoutMs = 2000;
inline constexpr int FrameGapMs = 35;
inline constexpr std::array VoiceIds{3, 51, 52, 53, 54, 55, 56, 57};
inline constexpr std::array VolumeValues{2, 4, 6, 8, 10};
inline constexpr std::array SpeedValues{6, 12, 18, 24, 30};
inline constexpr std::array PitchValues{2, 4, 6, 8, 10};
inline constexpr int DefaultVoiceIndex = 6;

struct Configuration {
    int volume = 2;
    int speed = 6;
    int pitch = 9;
    int voice_id = VoiceIds[DefaultVoiceIndex];
    bool operator==(const Configuration&) const = default;
};

enum class TextError { None, Empty, Unsupported, TooLong };

struct EncodedText {
    Bytes bytes;
    TextError error = TextError::None;
    [[nodiscard]] bool valid() const { return error == TextError::None; }
    [[nodiscard]] std::string_view message() const;
};

[[nodiscard]] EncodedText encode_text(std::string_view utf8);
[[nodiscard]] EncodedText encode_text(std::u16string_view utf16);
[[nodiscard]] Bytes text_frame(ByteView payload);
[[nodiscard]] Bytes status_query_frame();
[[nodiscard]] Bytes read_configuration_frame();
[[nodiscard]] std::optional<Configuration> parse_configuration(ByteView reply);
[[nodiscard]] int nearest_level(int value, const std::array<int, 5>& values);
[[nodiscard]] int speech_timeout_ms(std::ptrdiff_t bytes, int speed);
[[nodiscard]] Bytes volume_command(int level);
[[nodiscard]] Bytes speed_command(int level);
[[nodiscard]] Bytes pitch_command(int level);
[[nodiscard]] Bytes voice_command(int index);
[[nodiscard]] Bytes pitch_value_command(int value);
[[nodiscard]] Bytes voice_id_command(int id);
[[nodiscard]] std::string voice_label(int index);
[[nodiscard]] std::string voice_id_label(int id);

}
