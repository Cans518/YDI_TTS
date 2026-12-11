#include "core/frame_log.hpp"

namespace ydi {

std::string FrameEntry::hex() const
{
    constexpr std::string_view digits = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char byte : bytes) {
        if (!result.empty())
            result += ' ';
        result += digits[byte >> 4];
        result += digits[byte & 0xf];
    }
    return result;
}

void FrameLog::record(Milliseconds time, FrameDirection direction, ByteView bytes)
{
    if (capacity_ == 0 || bytes.empty())
        return;
    entries_.push_back({time, direction, Bytes(bytes)});
    if (entries_.size() > capacity_)
        entries_.pop_front();
}

std::string FrameLog::copy_text() const
{
    std::string result;
    for (const auto& entry : entries_) {
        result += std::to_string(entry.timestamp_ms);
        result += entry.direction == FrameDirection::Tx ? " ms TX " : " ms RX ";
        result += entry.hex();
        result += '\n';
    }
    return result;
}

}
