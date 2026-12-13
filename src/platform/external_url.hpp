#pragma once

#include <string_view>

namespace ydi {
[[nodiscard]] bool is_external_web_url(std::string_view url);
}
