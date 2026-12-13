#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
namespace desktop {
struct SerialWatch {
    int fd = -1;
    std::uint64_t generation = 0;
    bool writable = false;
    bool operator==(const SerialWatch&) const = default;
};

void eval(const std::string&);
void action(const std::string&, const std::string&);
void post(std::function<void()> task);
void update_event_sources();
SerialWatch serial_watch();
std::optional<std::int64_t> next_delay_ms();
void serial_io();
void timer_due();
void refresh_ports();
void shutdown();
void message(std::string);
void init(int argc, char** argv);
}
