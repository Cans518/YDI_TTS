#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ydi {

using Bytes = std::vector<std::uint8_t>;

inline constexpr auto baud_rate = 115200L;
inline constexpr int data_bits = 8;
inline constexpr int stop_bits = 1;
inline constexpr int frame_gap_ms = 35;
inline constexpr int normal_timeout_ms = 1000;
inline constexpr int config_timeout_ms = 2000;
inline constexpr std::ptrdiff_t max_text_bytes = 500;
inline constexpr std::size_t config_bytes = 18;
inline constexpr std::size_t status_bytes = 13;
inline constexpr std::uint8_t ack = 0x4f, nak = 0x45, config_header = 0x5f, status_header = 0x5e;
inline constexpr std::array volume_values{2, 4, 6, 8, 10};
inline constexpr std::array speed_values{6, 12, 18, 24, 30};
inline constexpr std::array pitch_values{2, 4, 6, 8, 10};
inline constexpr std::array voice_ids{3, 51, 52, 53, 54, 55, 56, 57};
inline constexpr int default_voice_id = voice_ids[6];

struct Configuration {
    int volume = 2;
    int speed = 6;
    int pitch = 9;
    int voice_id = default_voice_id;
};

inline Bytes text_frame(const Bytes& payload)
{
    if (payload.empty() || payload.size() > static_cast<std::size_t>(max_text_bytes))
        return {};
    const auto length = payload.size() + 2;
    Bytes frame{0xfd, static_cast<std::uint8_t>(length >> 8),
                static_cast<std::uint8_t>(length & 0xff), 0x01, 0x01};
    frame.insert(frame.end(), payload.begin(), payload.end());
    return frame;
}

inline Bytes status_query_frame() { return {0xfd, 0x00, 0x01, 0x21}; }
inline Bytes read_config_frame() { return {0xfd, 0x00, 0x01, 0x05}; }

inline std::int32_t speech_timeout_ms(std::ptrdiff_t bytes, int speed)
{
    const auto count = static_cast<std::int32_t>(std::clamp(bytes, std::ptrdiff_t{0}, max_text_bytes));
    const auto rate = std::clamp(speed, 1, 30);
    return 3000 + (count * 6000 + rate - 1) / rate;
}

namespace detail {

inline Bytes tag(char parameter, int value)
{
    const auto text = std::string("[") + parameter + std::to_string(value) + ']';
    return Bytes(text.begin(), text.end());
}

} // namespace detail

inline Bytes volume_command(int level)
{
    return detail::tag('v', volume_values[static_cast<std::size_t>(std::clamp(level, 0, 4))]);
}

inline Bytes speed_command(int level)
{
    return detail::tag('s', speed_values[static_cast<std::size_t>(std::clamp(level, 0, 4))]);
}

inline Bytes pitch_value_command(int pitch)
{
    return pitch >= 1 && pitch <= 10 ? detail::tag('t', pitch) : Bytes{};
}

inline Bytes pitch_command(int level)
{
    return level >= 0 && level < 5 ? pitch_value_command(pitch_values[static_cast<std::size_t>(level)]) : Bytes{};
}

inline Bytes voice_id_command(int voice_id)
{
    return voice_id >= 0 && voice_id <= 255 ? detail::tag('m', voice_id) : Bytes{};
}

inline Bytes voice_command(int index)
{
    return index >= 0 && index < 8 ? voice_id_command(voice_ids[static_cast<std::size_t>(index)]) : Bytes{};
}

inline Bytes sound_command(int pitch, int voice_id)
{
    auto tags = pitch_value_command(pitch);
    const auto voice = voice_id_command(voice_id);
    if (tags.empty() || voice.empty())
        return {};
    tags.insert(tags.end(), voice.begin(), voice.end());
    return tags;
}

inline std::optional<Configuration> parse_configuration(const std::uint8_t* reply, std::size_t size)
{
    if (!reply || size != config_bytes || reply[0] != config_header || reply[3] < 1 || reply[3] > 30 ||
        reply[4] > 10 || reply[5] < 1 || reply[5] > 10)
        return std::nullopt;
    return Configuration{reply[4], reply[3], reply[5], reply[6]};
}

enum class ExpectedReply { Acknowledgement, Configuration };
enum class Reply { Pending, Acknowledged, Rejected, Configuration, InvalidConfiguration };

// One parser per request. Feed arbitrarily split chunks until a reply completes.
class ResponseParser {
public:
    explicit ResponseParser(ExpectedReply expected) : expected_(expected) {}

    Reply feed(const Bytes& chunk)
    {
        for (const auto code : chunk) {
            if (reply_ != Reply::Pending)
                break;
            if (used_ != 0 || code == config_header || code == status_header) {
                packet_[used_++] = code;
                const bool is_config = packet_[0] == config_header;
                const auto size = is_config ? config_bytes : status_bytes;
                if (used_ == size) {
                    used_ = 0;
                    if (is_config && expected_ == ExpectedReply::Configuration) {
                        config_ = parse_configuration(packet_.data(), size);
                        reply_ = config_ ? Reply::Configuration : Reply::InvalidConfiguration;
                    }
                }
            } else if (code == nak) {
                reply_ = Reply::Rejected;
            } else if (code == ack && expected_ == ExpectedReply::Acknowledgement) {
                reply_ = Reply::Acknowledged;
            }
        }
        return reply_;
    }

    Reply reply() const { return reply_; }
    const std::optional<Configuration>& configuration() const { return config_; }

private:
    ExpectedReply expected_;
    Reply reply_ = Reply::Pending;
    std::array<std::uint8_t, config_bytes> packet_{};
    std::size_t used_ = 0;
    std::optional<Configuration> config_;
};

} // namespace ydi
