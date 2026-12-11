#pragma once

#include <cstdint>
#include <string_view>

namespace ydi::detail {

inline bool valid_utf8(std::string_view text)
{
    std::uint32_t code = 0;
    std::uint32_t minimum = 0;
    int remaining = 0;
    for (const unsigned char byte : text) {
        if (remaining == 0) {
            if (byte < 0x80)
                continue;
            if (byte >= 0xc2 && byte <= 0xdf) {
                remaining = 1;
                minimum = 0x80;
                code = byte & 0x1f;
            } else if (byte >= 0xe0 && byte <= 0xef) {
                remaining = 2;
                minimum = 0x800;
                code = byte & 0x0f;
            } else if (byte >= 0xf0 && byte <= 0xf4) {
                remaining = 3;
                minimum = 0x10000;
                code = byte & 0x07;
            } else {
                return false;
            }
        } else {
            if ((byte & 0xc0) != 0x80)
                return false;
            code = (code << 6) | (byte & 0x3f);
            if (--remaining == 0
                && (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)))
                return false;
        }
    }
    return remaining == 0;
}

}
