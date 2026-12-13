#include "platform/platform_host.hpp"
#include "platform/posix_serial_port.hpp"

#include <saucer/window.hpp>

#include <cstdlib>
#include <unistd.h>

namespace ydi::platform {

std::filesystem::path default_preferences_path()
{
    const auto home = std::getenv("HOME");
    return home && *home ? std::filesystem::path(home) / ".ydi-tts/preferences.json" : std::filesystem::path{};
}

std::string process_id() { return std::to_string(getpid()); }

std::shared_ptr<ISerialTransport> make_serial_port(const UiDispatcher& dispatch)
{
    return std::make_shared<posix::SerialPort>(dispatch);
}

std::optional<std::vector<PortInfo>> enumerate_serial_ports(bool include_bluetooth)
{
    return posix::enumerate_serial_ports(include_bluetooth);
}

WindowHost::WindowHost(saucer::window& window) : window_(window) {}
WindowHost::~WindowHost() = default;
void WindowHost::set_device_changed(std::function<void()>) {}
void WindowHost::minimize() { window_.set_minimized(true); }

}
