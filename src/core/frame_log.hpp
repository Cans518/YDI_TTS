#pragma once

#include "core/serial_transport.hpp"

#include <deque>

namespace ydi {

// TX records each attempted write. RX records each drained byte batch.
enum class FrameDirection { Tx, Rx };

struct FrameEntry {
    Milliseconds timestamp_ms;
    FrameDirection direction;
    Bytes bytes;
    [[nodiscard]] std::string hex() const;
};

class FrameLog {
public:
    explicit FrameLog(std::size_t capacity = 128) : capacity_(capacity) {}
    void record(Milliseconds time, FrameDirection direction, ByteView bytes);
    void clear() { entries_.clear(); }
    [[nodiscard]] const std::deque<FrameEntry>& entries() const { return entries_; }
    [[nodiscard]] std::string copy_text() const;

private:
    std::size_t capacity_;
    std::deque<FrameEntry> entries_;
};

}
