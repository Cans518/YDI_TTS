#pragma once

#include "core/tts_controller.hpp"

namespace ydi::win32 {

[[nodiscard]] std::vector<PortInfo> enumerate_ports();

}
