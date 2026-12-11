#pragma once

#include "core/tts_controller.hpp"

#include <span>

namespace ydi::win32 {

struct PortDevice {
    std::wstring instance_id;
    std::wstring enumerator;
    std::wstring service;
    std::vector<std::wstring> hardware_ids;
    std::vector<std::wstring> compatible_ids;
};

enum class PortKind { Unknown, Bluetooth, Physical };

struct PortCandidate {
    PortInfo port;
    PortKind kind;
};

[[nodiscard]] PortKind classify_port(const PortDevice& device);
[[nodiscard]] PortKind classify_registry_port(std::wstring_view value_name);
[[nodiscard]] std::vector<PortInfo> merge_serial_ports(std::span<const PortCandidate> devices,
    std::span<const PortCandidate> registry, bool include_bluetooth = false);
[[nodiscard]] std::vector<PortInfo> enumerate_serial_ports(bool include_bluetooth = false);

}
