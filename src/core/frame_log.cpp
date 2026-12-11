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
    if (capacity_ == 0 || byte_budget_ == 0 || bytes.empty())
        return;
    bytes = bytes.substr(0, byte_budget_);
    entries_.push_back({time, direction, Bytes(bytes)});
    while (entries_.size() > capacity_ || bytes_ > byte_budget_ - bytes.size()) {
        bytes_ -= entries_.front().bytes.size();
        entries_.pop_front();
    }
    bytes_ += bytes.size();
    ++revision_;
}

void FrameLog::clear()
{
    if (entries_.empty())
        return;
    entries_.clear();
    bytes_ = 0;
    ++revision_;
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
