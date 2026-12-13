#include "platform/win32_port_enumerator.hpp"

#include "platform/win32_detail.hpp"

#include <initguid.h>
#include <devguid.h>
#include <ntddser.h>
#include <setupapi.h>
#include <wil/resource.h>

#include <algorithm>
#include <map>

namespace ydi::win32 {
namespace {

using UniqueDeviceInfo = wil::unique_any_handle_invalid<decltype(&SetupDiDestroyDeviceInfoList),
                                                        SetupDiDestroyDeviceInfoList>;

bool equal_component(std::wstring_view value, std::wstring_view component)
{
    return value.size() == component.size()
        && CompareStringOrdinal(value.data(), static_cast<int>(value.size()),
                                component.data(), static_cast<int>(component.size()), TRUE) == CSTR_EQUAL;
}

bool bluetooth_component(std::wstring_view component)
{
    return equal_component(component, L"BTHENUM") || equal_component(component, L"BTH");
}

bool physical_component(std::wstring_view component)
{
    return equal_component(component, L"USB") || equal_component(component, L"FTDIBUS")
        || equal_component(component, L"PCI") || equal_component(component, L"ACPI");
}

template<class Predicate>
bool has_component(const PortDevice& device, Predicate matches)
{
    const auto id_matches = [&](std::wstring_view id) {
        const auto separator = id.find(L'\\');
        return separator != std::wstring_view::npos && matches(id.substr(0, separator));
    };
    return matches(device.enumerator) || id_matches(device.instance_id)
        || std::ranges::any_of(device.hardware_ids, id_matches)
        || std::ranges::any_of(device.compatible_ids, id_matches);
}

std::wstring property(HDEVINFO devices, SP_DEVINFO_DATA& device, DWORD id, DWORD expected_type)
{
    DWORD size = 0;
    SetupDiGetDeviceRegistryPropertyW(devices, &device, id, nullptr, nullptr, 0, &size);
    if (!size || size % sizeof(wchar_t))
        return {};
    std::wstring data(size / sizeof(wchar_t), L'\0');
    DWORD type = 0;
    DWORD used = 0;
    if (!SetupDiGetDeviceRegistryPropertyW(devices, &device, id, &type,
                                           reinterpret_cast<BYTE*>(data.data()), size, &used)
        || type != expected_type || used > size || used % sizeof(wchar_t))
        return {};
    data.resize(used / sizeof(wchar_t));
    return data;
}

std::wstring string_property(HDEVINFO devices, SP_DEVINFO_DATA& device, DWORD id)
{
    auto data = property(devices, device, id, REG_SZ);
    const auto end = data.find(L'\0');
    if (end == std::wstring::npos)
        return {};
    data.resize(end);
    return data;
}

std::vector<std::wstring> multi_string_property(HDEVINFO devices, SP_DEVINFO_DATA& device, DWORD id)
{
    const auto data = property(devices, device, id, REG_MULTI_SZ);
    if (!data.ends_with(std::wstring_view(L"\0\0", 2)))
        return {};
    std::vector<std::wstring> result;
    std::wstring_view remaining(data);
    while (!remaining.empty() && remaining.front() != L'\0') {
        const auto end = remaining.find(L'\0');
        result.emplace_back(remaining.substr(0, end));
        remaining.remove_prefix(end + 1);
    }
    return result;
}

std::wstring instance_id(HDEVINFO devices, SP_DEVINFO_DATA& device)
{
    DWORD size = 0;
    SetupDiGetDeviceInstanceIdW(devices, &device, nullptr, 0, &size);
    if (!size)
        return {};
    std::wstring result(size, L'\0');
    if (!SetupDiGetDeviceInstanceIdW(devices, &device, result.data(), size, nullptr))
        return {};
    const auto end = result.find(L'\0');
    if (end == std::wstring::npos)
        return {};
    result.resize(end);
    return result;
}

void setup_ports(std::vector<PortCandidate>& ports, const GUID& guid, DWORD flags)
{
    const UniqueDeviceInfo devices(SetupDiGetClassDevsW(&guid, nullptr, nullptr, DIGCF_PRESENT | flags));
    if (!devices)
        return;

    for (DWORD index = 0;; ++index) {
        SP_DEVINFO_DATA device{};
        device.cbSize = sizeof(device);
        if (!SetupDiEnumDeviceInfo(devices.get(), index, &device))
            break;

        const auto handle = SetupDiOpenDevRegKey(devices.get(), &device, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_QUERY_VALUE);
        if (handle == INVALID_HANDLE_VALUE)
            continue;
        const wil::unique_hkey registry(handle);
        wchar_t port[64]{};
        DWORD size = sizeof(port);
        if (RegGetValueW(registry.get(), nullptr, L"PortName", RRF_RT_REG_SZ, nullptr, port, &size) != ERROR_SUCCESS
            || !detail::is_com_name(port))
            continue;

        auto description = string_property(devices.get(), device, SPDRP_FRIENDLYNAME);
        if (description.empty())
            description = string_property(devices.get(), device, SPDRP_DEVICEDESC);
        const PortDevice evidence{
            instance_id(devices.get(), device),
            string_property(devices.get(), device, SPDRP_ENUMERATOR_NAME),
            string_property(devices.get(), device, SPDRP_SERVICE),
            multi_string_property(devices.get(), device, SPDRP_HARDWAREID),
            multi_string_property(devices.get(), device, SPDRP_COMPATIBLEIDS)
        };
        ports.push_back({{detail::utf8(port), detail::utf8(description)}, classify_port(evidence)});
    }
}

std::vector<PortCandidate> registry_ports()
{
    std::vector<PortCandidate> ports;
    wil::unique_hkey registry;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DEVICEMAP\\SERIALCOMM",
                      0, KEY_QUERY_VALUE, registry.put()) != ERROR_SUCCESS)
        return ports;
    for (DWORD index = 0;; ++index) {
        wchar_t name[1024]{};
        wchar_t port[64]{};
        DWORD name_size = static_cast<DWORD>(std::size(name));
        DWORD port_size = sizeof(port) - sizeof(wchar_t);
        DWORD type = 0;
        const auto status = RegEnumValueW(registry.get(), index, name, &name_size, nullptr, &type,
                                           reinterpret_cast<BYTE*>(port), &port_size);
        if (status == ERROR_MORE_DATA)
            continue;
        if (status != ERROR_SUCCESS)
            break;
        if (type == REG_SZ && detail::is_com_name(port))
            ports.push_back({{detail::utf8(port), {}}, classify_registry_port({name, name_size})});
    }
    return ports;
}

}

PortKind classify_port(const PortDevice& device)
{
    if (has_component(device, physical_component))
        return PortKind::Physical;
    if (has_component(device, bluetooth_component) || equal_component(device.service, L"BthModem"))
        return PortKind::Bluetooth;
    return PortKind::Unknown;
}

PortKind classify_registry_port(std::wstring_view value_name)
{
    constexpr std::wstring_view prefix = L"\\Device\\BthModem";
    if (value_name.size() > prefix.size() && equal_component(value_name.substr(0, prefix.size()), prefix)
        && value_name.find_first_not_of(L"0123456789", prefix.size()) == std::wstring_view::npos)
        return PortKind::Bluetooth;
    return PortKind::Unknown;
}

namespace {

std::vector<PortInfo> merge_ports(std::span<const PortCandidate> devices,
    std::span<const PortCandidate> registry, bool include_bluetooth, bool include_all_registry_ports)
{
    std::map<std::string, PortCandidate> merged;
    const auto merge = [&](const PortCandidate& candidate) {
        auto [entry, inserted] = merged.try_emplace(candidate.port.name, candidate);
        auto& current = entry->second;
        if (!inserted && (candidate.kind > current.kind
            || (candidate.kind == current.kind && current.port.description.empty())))
            current = candidate;
    };
    for (const auto& device : devices)
        merge(device);

    const auto visible = [include_bluetooth](const auto& entry) {
        return include_bluetooth || entry.second.kind != PortKind::Bluetooth;
    };
    const bool use_bluetooth_fallback = include_all_registry_ports || std::ranges::none_of(merged, visible);
    for (const auto& entry : registry) {
        if (entry.kind != PortKind::Bluetooth || use_bluetooth_fallback || merged.contains(entry.port.name))
            merge(entry);
    }
    std::vector<PortInfo> result;
    for (auto& entry : merged) {
        if (visible(entry))
            result.push_back(std::move(entry.second.port));
    }
    return result;
}

}

std::vector<PortInfo> merge_serial_ports(std::span<const PortCandidate> devices,
    std::span<const PortCandidate> registry, bool include_bluetooth)
{
    return merge_ports(devices, registry, include_bluetooth, false);
}

std::vector<PortInfo> enumerate_serial_ports(bool include_bluetooth)
{
    std::vector<PortCandidate> devices;
    setup_ports(devices, GUID_DEVINTERFACE_COMPORT, DIGCF_DEVICEINTERFACE);
    setup_ports(devices, GUID_DEVCLASS_PORTS, 0);
    // Registry-only ports must remain discoverable as other devices arrive.
    return merge_ports(devices, registry_ports(), include_bluetooth, true);
}

}
