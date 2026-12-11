#pragma once

#include <windows.h>

#include <utf8.h>

#include <iterator>
#include <string>
#include <string_view>

namespace ydi::win32::detail {

inline std::wstring widen(std::string_view value)
{
    try {
        std::wstring wide;
        ::utf8::utf8to16(value.begin(), value.end(), std::back_inserter(wide));
        return wide;
    } catch (const ::utf8::exception&) {
        return {};
    }
}

inline std::string utf8(std::wstring_view value)
{
    try {
        std::string encoded;
        ::utf8::utf16to8(value.begin(), value.end(), std::back_inserter(encoded));
        return encoded;
    } catch (const ::utf8::exception&) {
        return {};
    }
}

inline bool is_com_name(std::wstring_view name)
{
    return name.size() > 3 && name.starts_with(L"COM")
        && name.find_first_not_of(L"0123456789", 3) == std::wstring_view::npos;
}

}
