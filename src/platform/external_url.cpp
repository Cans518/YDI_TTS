#include "platform/external_url.hpp"

#include <utf8.h>

#include <algorithm>

namespace ydi {

bool is_external_web_url(std::string_view url)
{
    const auto scheme = url.find("://");
    if (scheme != 4 && scheme != 5)
        return false;
    const auto protocol = url.substr(0, scheme);
    const auto matches = [protocol](std::string_view expected) {
        return std::ranges::equal(protocol, expected, [](char left, char right) {
            return (left >= 'A' && left <= 'Z' ? left + ('a' - 'A') : left) == right;
        });
    };
    const auto rest = url.substr(scheme + 3);
    return (matches("http") || matches("https"))
        && !rest.empty() && rest.find_first_of("/?#") != 0
        && std::ranges::none_of(url, [](unsigned char ch) { return ch <= ' ' || ch == 127 || ch == '\\' || ch == '"'; })
        && utf8::is_valid(url);
}

}
