#pragma once

#include "core/serial_transport.hpp"

#include <deque>

namespace ydi {

// TX records each attempted write. RX records each drained byte batch.
enum class FrameDirection { Tx, Rx };

struct FrameEntry {
    std::uint64_t id;
    Milliseconds timestamp_ms;
    FrameDirection direction;
    Bytes bytes;
    [[nodiscard]] std::string hex() const;
};

class FrameLog {
public:
    explicit FrameLog(std::size_t capacity = 128, std::size_t byte_budget = 64 * 1024)
        : capacity_(capacity), byte_budget_(byte_budget) {}
    void record(Milliseconds time, FrameDirection direction, ByteView bytes);
    void clear();
    [[nodiscard]] std::uint64_t revision() const { return revision_; }
    [[nodiscard]] const std::deque<FrameEntry>& entries() const { return entries_; }
    [[nodiscard]] std::string copy_text() const;

private:
    std::size_t capacity_;
    std::size_t byte_budget_;
    std::size_t bytes_ = 0;
    std::uint64_t revision_ = 0;
    std::deque<FrameEntry> entries_;
};

}
