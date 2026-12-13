#include "core/tts_protocol.hpp"

#include <utf8.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <ranges>
#include <utility>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <iconv.h>
#endif

namespace ydi {
namespace {

bool whitespace(char16_t code)
{
    return (code >= 0x09 && code <= 0x0d) || code == 0x20 || code == 0x85 || code == 0xa0
        || code == 0x1680 || (code >= 0x2000 && code <= 0x200a) || code == 0x2028
        || code == 0x2029 || code == 0x202f || code == 0x205f || code == 0x3000;
}

Bytes tag(char parameter, int value)
{
    return std::string("[") + parameter + std::to_string(value) + ']';
}

}

std::string_view EncodedText::message() const
{
    switch (error) {
    case TextError::Empty: return "请输入要播报的文本内容。";
    case TextError::Unsupported: return "包含模块不支持的字符，请移除表情或生僻符号。";
    case TextError::TooLong: return "文本超出 500 字节（GBK）上限，请精简后发送。";
    case TextError::None: return {};
    }
    return {};
}

EncodedText encode_text(std::string_view utf8)
{
    if (utf8.empty())
        return {{}, TextError::Empty};

    if (utf8.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return {{}, TextError::Unsupported};
    try {
        return encode_text(utf8::utf8to16(utf8));
    } catch (const utf8::exception&) {
        return {{}, TextError::Unsupported};
    }
}

EncodedText encode_text(std::u16string_view utf16)
{
    if (std::ranges::all_of(utf16, whitespace))
        return {{}, TextError::Empty};

    try {
        static_cast<void>(utf8::utf16to8(utf16));
    } catch (const utf8::exception&) {
        return {{}, TextError::Unsupported};
    }

#ifdef _WIN32
    if (utf16.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return {{}, TextError::Unsupported};
    const std::wstring wide(utf16.begin(), utf16.end());
    const auto size = static_cast<int>(wide.size());

    BOOL substituted = FALSE;
    const int length = WideCharToMultiByte(936, WC_NO_BEST_FIT_CHARS, wide.data(), size, nullptr, 0,
                                           nullptr, &substituted);
    if (length <= 0 || substituted)
        return {{}, TextError::Unsupported};

    Bytes bytes(static_cast<std::size_t>(length), '\0');
    substituted = FALSE;
    const int written = WideCharToMultiByte(936, WC_NO_BEST_FIT_CHARS, wide.data(), size, bytes.data(),
                                            length, nullptr, &substituted);
    if (written != length || substituted)
        return {{}, TextError::Unsupported};
#else
    auto input = utf8::utf16to8(utf16);
    const auto converter = iconv_open("GBK", "UTF-8");
    if (converter == (iconv_t)-1)
        return {{}, TextError::Unsupported};
    const struct ConverterGuard {
        iconv_t handle;
        ~ConverterGuard() { iconv_close(handle); }
    } guard{converter};
    Bytes bytes(input.size() * 2, '\0');
    auto src = input.data();
    auto dst = bytes.data();
    auto remaining = input.size(), space = bytes.size();
    auto result = iconv(converter, &src, &remaining, &dst, &space);
    if (result != 0 || remaining)
        return {{}, TextError::Unsupported};
    bytes.resize(bytes.size() - space);
#endif
    const auto error = bytes.size() > MaxTextBytes ? TextError::TooLong : TextError::None;
    return {std::move(bytes), error};
}

Bytes text_frame(ByteView payload)
{
    if (payload.empty() || payload.size() > MaxTextBytes)
        return {};
    const auto length = payload.size() + 2;
    Bytes frame{'\xfd', static_cast<char>(length >> 8), static_cast<char>(length & 0xff), '\x01', '\x01'};
    return frame.append(payload);
}

Bytes status_query_frame() { return Bytes("\xfd\x00\x01\x21", 4); }
Bytes read_configuration_frame() { return Bytes("\xfd\x00\x01\x05", 4); }

std::optional<Configuration> parse_configuration(ByteView reply)
{
    if (reply.size() != 18 || reply.front() != '\x5f')
        return std::nullopt;
    const Configuration config{static_cast<unsigned char>(reply[4]), static_cast<unsigned char>(reply[3]),
                               static_cast<unsigned char>(reply[5]), static_cast<unsigned char>(reply[6])};
    if (config.speed < 1 || config.speed > 30 || config.volume > 10 || config.pitch < 1 || config.pitch > 10)
        return std::nullopt;
    return config;
}

int nearest_level(int value, const std::array<int, 5>& values)
{
    const auto distance = [value](int candidate) {
        const auto difference = static_cast<std::int64_t>(value) - candidate;
        return difference < 0 ? -difference : difference;
    };
    const auto closest = std::ranges::min_element(values, {}, distance);
    return static_cast<int>(closest - values.begin());
}

int speech_timeout_ms(std::ptrdiff_t bytes, int speed)
{
    const auto count = std::clamp<std::ptrdiff_t>(bytes, 0, MaxTextBytes);
    const auto rate = std::clamp(speed, 1, 30);
    return 3000 + static_cast<int>((count * 6000 + rate - 1) / rate);
}

Bytes volume_command(int level) { return tag('v', VolumeValues[static_cast<std::size_t>(std::clamp(level, 0, 4))]); }
Bytes speed_command(int level) { return tag('s', SpeedValues[static_cast<std::size_t>(std::clamp(level, 0, 4))]); }
Bytes pitch_command(int level) { return level >= 0 && level < 5 ? tag('t', PitchValues[static_cast<std::size_t>(level)]) : Bytes{}; }
Bytes voice_command(int index) { return index >= 0 && index < 8 ? tag('m', VoiceIds[static_cast<std::size_t>(index)]) : Bytes{}; }
Bytes pitch_value_command(int value) { return value >= 1 && value <= 10 ? tag('t', value) : Bytes{}; }
Bytes voice_id_command(int id) { return id >= 0 && id <= 255 ? tag('m', id) : Bytes{}; }

std::string voice_label(int index)
{
    constexpr std::array<std::string_view, VoiceIds.size()> categories{
        "女声", "男声", "男声", "女声", "特殊音色", "女童声", "男童声", "男童声"};
    if (index < 0 || index >= static_cast<int>(categories.size()))
        return {};
    return "音色 0" + std::to_string(index + 1) + " · " + std::string(categories[static_cast<std::size_t>(index)]);
}

std::string voice_id_label(int id)
{
    const auto voice = std::ranges::find(VoiceIds, id);
    return voice != VoiceIds.end() ? voice_label(static_cast<int>(voice - VoiceIds.begin()))
                                  : "模块音色 · ID " + std::to_string(id);
}

}
