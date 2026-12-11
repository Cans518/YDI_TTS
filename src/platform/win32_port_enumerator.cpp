#include "platform/win32_port_enumerator.hpp"

#include "platform/win32_detail.hpp"

#include <initguid.h>
#include <devguid.h>
#include <ntddser.h>
#include <setupapi.h>

#include <map>
#include <type_traits>

namespace ydi::win32 {
namespace {

using Ports = std::map<std::string, std::string>;

struct CloseRegistryKey {
    void operator()(HKEY key) const { RegCloseKey(key); }
};
using RegistryKey = std::unique_ptr<std::remove_pointer_t<HKEY>, CloseRegistryKey>;

std::wstring property(HDEVINFO devices, SP_DEVINFO_DATA& device, DWORD id)
{
    DWORD size = 0;
    SetupDiGetDeviceRegistryPropertyW(devices, &device, id, nullptr, nullptr, 0, &size);
    if (!size)
        return {};
    std::wstring data(size / sizeof(wchar_t) + 1, L'\0');
    DWORD type = 0;
    if (!SetupDiGetDeviceRegistryPropertyW(devices, &device, id, &type,
                                           reinterpret_cast<BYTE*>(data.data()), size, nullptr)
        || type != REG_SZ)
        return {};
    data.resize(std::char_traits<wchar_t>::length(data.c_str()));
    return data;
}

void setup_ports(Ports& ports, const GUID& guid, DWORD flags)
{
    const auto devices = SetupDiGetClassDevsW(&guid, nullptr, nullptr, DIGCF_PRESENT | flags);
    if (devices == INVALID_HANDLE_VALUE)
        return;
    const auto release = [](void* set) { SetupDiDestroyDeviceInfoList(set); };
    const std::unique_ptr<void, decltype(release)> guard(devices, release);

    for (DWORD index = 0;; ++index) {
        SP_DEVINFO_DATA device{};
        device.cbSize = sizeof(device);
        if (!SetupDiEnumDeviceInfo(devices, index, &device))
            break;

        const auto key = SetupDiOpenDevRegKey(devices, &device, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_QUERY_VALUE);
        if (key == INVALID_HANDLE_VALUE)
            continue;
        const RegistryKey registry(key);
        wchar_t port[64]{};
        DWORD size = sizeof(port);
        if (RegGetValueW(key, nullptr, L"PortName", RRF_RT_REG_SZ, nullptr, port, &size) != ERROR_SUCCESS
            || !detail::is_com_name(port))
            continue;

        auto description = property(devices, device, SPDRP_FRIENDLYNAME);
        if (description.empty())
            description = property(devices, device, SPDRP_DEVICEDESC);
        auto& value = ports[detail::utf8(port)];
        if (value.empty())
            value = detail::utf8(description);
    }
}

void registry_ports(Ports& ports)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DEVICEMAP\\SERIALCOMM",
                      0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return;
    const RegistryKey registry(key);
    for (DWORD index = 0;; ++index) {
        wchar_t name[1024]{};
        wchar_t port[64]{};
        DWORD name_size = static_cast<DWORD>(std::size(name));
        DWORD port_size = sizeof(port) - sizeof(wchar_t);
        DWORD type = 0;
        const auto status = RegEnumValueW(key, index, name, &name_size, nullptr, &type,
                                           reinterpret_cast<BYTE*>(port), &port_size);
        if (status == ERROR_MORE_DATA)
            continue;
        if (status != ERROR_SUCCESS)
            break;
        if (type == REG_SZ && detail::is_com_name(port))
            ports.try_emplace(detail::utf8(port));
    }
}

}

std::vector<PortInfo> enumerate_ports()
{
    Ports ports;
    setup_ports(ports, GUID_DEVINTERFACE_COMPORT, DIGCF_DEVICEINTERFACE);
    setup_ports(ports, GUID_DEVCLASS_PORTS, 0);
    if (ports.empty())
        registry_ports(ports);

    std::vector<PortInfo> result;
    result.reserve(ports.size());
    for (auto& [name, description] : ports)
        result.push_back({name, std::move(description)});
    return result;
}

}
