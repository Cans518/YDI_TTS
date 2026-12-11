#pragma once

#include <windows.h>

#include <limits>
#include <memory>
#include <string>
#include <string_view>

namespace ydi::win32::detail {

struct CloseHandleDeleter {
    void operator()(HANDLE handle) const { CloseHandle(handle); }
};
using UniqueHandle = std::unique_ptr<void, CloseHandleDeleter>;

inline std::wstring widen(std::string_view value)
{
    if (value.empty() || value.size() > INT_MAX)
        return {};
    const auto size = static_cast<int>(value.size());
    const auto count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), size, nullptr, 0);
    std::wstring result(static_cast<std::size_t>(count), L'\0');
    if (count && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), size, result.data(), count))
        return {};
    return result;
}

inline std::string utf8(std::wstring_view value)
{
    if (value.empty() || value.size() > INT_MAX)
        return {};
    const auto size = static_cast<int>(value.size());
    const auto count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), size, nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(count), '\0');
    if (count && !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), size, result.data(), count, nullptr, nullptr))
        return {};
    return result;
}

inline bool is_com_name(std::wstring_view name)
{
    return name.size() > 3 && name.starts_with(L"COM")
        && name.find_first_not_of(L"0123456789", 3) == std::wstring_view::npos;
}

}
