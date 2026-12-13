#include "app/mock_transport.hpp"

#include <algorithm>
#include <charconv>

namespace ydi::app {
namespace {

enum class Response { Normal, Reject, Silent };

// Command tags and speech share the same frame type. Only a payload made up
// entirely of supported tags updates the registers.
bool apply_tags(ByteView payload, Configuration& config)
{
    auto next = config;
    while (!payload.empty()) {
        const auto end = payload.find(']');
        if (payload.front() != '[' || end < 3 || end == ByteView::npos)
            return false;
        int value = 0;
        const auto end_value = payload.data() + end;
        const auto [ptr, ec] = std::from_chars(payload.data() + 2, end_value, value);
        if (ec != std::errc{} || ptr != end_value)
            return false;
        switch (payload[1]) {
        case 'v':
            if (value < 0 || value > 10) return false;
            next.volume = value;
            break;
        case 's':
            if (value < 1 || value > 30) return false;
            next.speed = value;
            break;
        case 't':
            if (value < 1 || value > 10) return false;
            next.pitch = value;
            break;
        case 'm':
            if (value < 0 || value > 255) return false;
            next.voice_id = value;
            break;
        default: return false;
        }
        payload.remove_prefix(end + 1);
    }
    config = next;
    return true;
}

Bytes configuration_reply(const Configuration& config)
{
    Bytes reply("\x5f\xa8\x03\x00\x00\x00\x00\x01\x01\x02\x00\x00\x00\x00\x00\x00\x00\x01", 18);
    reply[3] = static_cast<char>(config.speed);
    reply[4] = static_cast<char>(config.volume);
    reply[5] = static_cast<char>(config.pitch);
    reply[6] = static_cast<char>(config.voice_id);
    return reply;
}

}

struct MockTransport::Device {
    struct Port {
        std::string_view name;
        std::string_view description;
        Response response;
        bool bluetooth;
    };

    static constexpr Port Ports[]{
        {"COM7", "长风 TTS 虚拟模块（正常）", Response::Normal, false},
        {"COM8", "长风 TTS 虚拟模块（模拟拒绝 0x45）", Response::Reject, false},
        {"COM9", "长风 TTS 虚拟模块（模拟超时无响应）", Response::Silent, false},
        {"COM12", "蓝牙链接上的标准串行（虚拟）", Response::Normal, true},
    };

    Configuration config{.volume = 8, .speed = 17, .pitch = 9, .voice_id = 57};
};

MockTransport::MockTransport(IScheduler& scheduler) : scheduler_(scheduler), devices_(std::size(Device::Ports)) {}
MockTransport::~MockTransport() { close(); }

std::vector<PortInfo> MockTransport::enumerate_ports(bool include_bluetooth)
{
    std::vector<PortInfo> ports;
    for (const auto& port : Device::Ports) {
        if (include_bluetooth || !port.bluetooth)
            ports.push_back({std::string(port.name), std::string(port.description)});
    }
    return ports;
}

bool MockTransport::open(std::string_view port, const SerialSettings&)
{
    close();
    const auto match = std::ranges::find(Device::Ports, port, &Device::Port::name);
    if (match == std::end(Device::Ports))
        return false;
    connection_ = std::make_shared<int>();
    port_ = static_cast<std::size_t>(match - std::begin(Device::Ports));
    return true;
}

void MockTransport::close() noexcept
{
    connection_.reset();
    if (timer_) {
        scheduler_.cancel(*timer_);
        timer_.reset();
    }
    pending_.clear();
    received_.clear();
    port_.reset();
}

std::ptrdiff_t MockTransport::write(ByteView frame, WriteId id)
{
    if (!port_)
        return -1;
    const auto written = static_cast<std::ptrdiff_t>(frame.size());
    const auto response = Device::Ports[*port_].response;
    if (response == Response::Silent)
        return written;

    auto& config = devices_[*port_].config;
    Bytes reply = "\x4f";
    Milliseconds delay = 40;
    if (response == Response::Reject) {
        reply = "\x45";
    } else if (frame == read_configuration_frame()) {
        reply = configuration_reply(config);
        delay = 60;
    } else if (frame != status_query_frame()) {
        if (frame.size() <= 5 || frame.size() > MaxTextBytes + 5 || frame != text_frame(frame.substr(5))) {
            reply = "\x45";
        } else if (const auto payload = frame.substr(5); !apply_tags(payload, config)) {
            const auto bytes = static_cast<Milliseconds>(payload.size());
            delay = 1500 + std::min<Milliseconds>(2000, bytes * 450 / config.speed);
        }
    }

    pending_.push_back({delay, {id, std::move(reply)}, event_handler()});
    if (!timer_)
        schedule_reply();
    return written;
}

void MockTransport::schedule_reply()
{
    timer_ = scheduler_.schedule_after(pending_.front().delay, [this, connection = std::weak_ptr(connection_)] {
        if (connection.expired())
            return;
        timer_.reset();
        auto reply = std::move(pending_.front());
        pending_.pop_front();
        received_.push_back(std::move(reply.batch));
        if (!pending_.empty())
            schedule_reply();
        if (reply.handler)
            reply.handler(Event::Readable);
    });
}

}
