#include "core/frame_log.hpp"

#include <format>
#include <iterator>

namespace ydi {

std::string FrameEntry::hex() const
{
    constexpr std::string_view digits = "0123456789ABCDEF";
    std::string result;
    if (!bytes.empty())
        result.reserve(bytes.size() * 3 - 1);
    for (const unsigned char byte : bytes) {
        if (!result.empty())
            result.push_back(' ');
        result.push_back(digits[byte >> 4]);
        result.push_back(digits[byte & 0x0f]);
    }
    return result;
}

void FrameLog::record(Milliseconds time, FrameDirection direction, ByteView bytes)
{
    if (capacity_ == 0 || byte_budget_ == 0 || bytes.empty())
        return;
    bytes = bytes.substr(0, byte_budget_);
    entries_.push_back({revision_ + 1, time, direction, Bytes(bytes)});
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
    result.reserve(bytes_ * 3 + entries_.size() * 27);
    for (const auto& entry : entries_)
        std::format_to(std::back_inserter(result), "{} ms {} {}\n", entry.timestamp_ms,
                       entry.direction == FrameDirection::Tx ? "TX" : "RX", entry.hex());
    return result;
}

}
