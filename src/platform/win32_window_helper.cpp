#include "platform/win32_window_helper.hpp"

#include "platform/win32_detail.hpp"

#include <commctrl.h>
#include <dbt.h>
#include <dwmapi.h>
#include <ntddser.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace ydi::win32 {
namespace {

constexpr UINT_PTR SubclassId = 1;

int pixels(int logical, UINT dpi)
{
    return MulDiv(logical, static_cast<int>(dpi), 96);
}

}

WindowPosition clamp_position(WindowPosition requested, const RECT& area, int width, int height) noexcept
{
    const auto left = static_cast<int>(area.left);
    const auto top = static_cast<int>(area.top);
    const auto max_x = std::max(left, static_cast<int>(area.right) - width);
    const auto max_y = std::max(top, static_cast<int>(area.bottom) - height);
    return {std::clamp(requested.x, left, max_x), std::clamp(requested.y, top, max_y)};
}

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
        && !detail::widen(url).empty();
}

bool open_external_url(std::string_view url)
{
    if (!is_external_web_url(url))
        return false;
    const auto value = detail::widen(url);
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", value.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

bool is_system_dark_mode()
{
    DWORD light = 1;
    DWORD size = sizeof(light);
    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                        L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) == ERROR_SUCCESS
        && light == 0;
}

std::filesystem::path default_preferences_path()
{
    const auto size = GetEnvironmentVariableW(L"APPDATA", nullptr, 0);
    if (size) {
        std::wstring appdata(size, L'\0');
        const auto length = GetEnvironmentVariableW(L"APPDATA", appdata.data(), size);
        if (length && length < size) {
            appdata.resize(length);
            return std::filesystem::path(appdata) / L"Yidian/YDI_TTS/preferences.json";
        }
    }
    PWSTR path = nullptr;
    const auto status = SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_DONT_VERIFY, nullptr, &path);
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> folder(path, CoTaskMemFree);
    if (FAILED(status))
        return {};
    return std::filesystem::path(folder.get()) / L"Yidian/YDI_TTS/preferences.json";
}

WindowHelper::WindowHelper(HWND window) : window_(window), dpi_(GetDpiForWindow(window))
{
    if (!SetWindowSubclass(window_, window_proc, SubclassId, reinterpret_cast<DWORD_PTR>(this)))
        throw std::runtime_error("SetWindowSubclass failed");

    const auto corners = DWMWCP_ROUND;
    DwmSetWindowAttribute(window_, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
    const MARGINS margins{1, 1, 1, 1};
    DwmExtendFrameIntoClientArea(window_, &margins);

    const auto icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
    if (icon) {
        SendMessageW(window_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
        SendMessageW(window_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
    }

    DEV_BROADCAST_DEVICEINTERFACE_W filter{};
    filter.dbcc_size = sizeof(filter);
    filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    filter.dbcc_classguid = GUID_DEVINTERFACE_COMPORT;
    devices_ = RegisterDeviceNotificationW(window_, &filter, DEVICE_NOTIFY_WINDOW_HANDLE);
    SetWindowPos(window_, nullptr, 0, 0, pixels(Width, dpi_), pixels(Height, dpi_),
                 SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

WindowHelper::~WindowHelper()
{
    if (devices_)
        UnregisterDeviceNotification(devices_);
    if (window_)
        RemoveWindowSubclass(window_, window_proc, SubclassId);
}

void WindowHelper::set_device_changed(std::function<void()> callback)
{
    devices_changed_ = std::move(callback);
}

std::optional<WindowPosition> WindowHelper::position() const
{
    RECT rect{};
    if (IsIconic(window_)) {
        WINDOWPLACEMENT placement{};
        placement.length = sizeof(placement);
        if (!GetWindowPlacement(window_, &placement))
            return {};
        rect = placement.rcNormalPosition;
        // WINDOWPLACEMENT reports work-area coordinates for a regular top-level window.
        if (!(GetWindowLongPtrW(window_, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) {
            MONITORINFO info{};
            info.cbSize = sizeof(info);
            if (GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &info))
                OffsetRect(&rect, info.rcWork.left - info.rcMonitor.left, info.rcWork.top - info.rcMonitor.top);
        }
    } else if (!GetWindowRect(window_, &rect)) {
        return {};
    }
    return WindowPosition{static_cast<int>(rect.left), static_cast<int>(rect.top)};
}

void WindowHelper::restore_position(WindowPosition requested)
{
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    const auto monitor = MonitorFromPoint({requested.x, requested.y}, MONITOR_DEFAULTTONEAREST);
    if (!GetMonitorInfoW(monitor, &info))
        return;

    const auto target = clamp_position(requested, info.rcWork, pixels(Width, dpi_), pixels(Height, dpi_));
    SetWindowPos(window_, nullptr, target.x, target.y, 0, 0, SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
    // A DPI change can resize and reposition the HWND during SetWindowPos.
    const auto adjusted = clamp_position(requested, info.rcWork, pixels(Width, dpi_), pixels(Height, dpi_));
    SetWindowPos(window_, nullptr, adjusted.x, adjusted.y, 0, 0, SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
}

void WindowHelper::set_always_on_top(bool enabled)
{
    SetWindowPos(window_, enabled ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void WindowHelper::minimize()
{
    ShowWindow(window_, SW_MINIMIZE);
}

LRESULT CALLBACK WindowHelper::window_proc(HWND window, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data)
{
    auto& helper = *reinterpret_cast<WindowHelper*>(data);
    switch (msg) {
    case WM_NCDESTROY:
        if (const auto devices = std::exchange(helper.devices_, nullptr))
            UnregisterDeviceNotification(devices);
        RemoveWindowSubclass(window, window_proc, SubclassId);
        helper.window_ = nullptr;
        helper.devices_changed_ = {};
        break;
    case WM_DPICHANGED:
        helper.dpi_ = HIWORD(wp);
        break;
    case WM_GETMINMAXINFO: {
        const auto result = DefSubclassProc(window, msg, wp, lp);
        auto& size = *reinterpret_cast<MINMAXINFO*>(lp);
        size.ptMinTrackSize = size.ptMaxTrackSize = {pixels(Width, helper.dpi_), pixels(Height, helper.dpi_)};
        return result;
    }
    case WM_WINDOWPOSCHANGING: {
        auto& pos = *reinterpret_cast<WINDOWPOS*>(lp);
        if (!(pos.flags & SWP_NOSIZE) && !IsIconic(window) && pos.x != -32000 && pos.y != -32000) {
            pos.cx = pixels(Width, helper.dpi_);
            pos.cy = pixels(Height, helper.dpi_);
        }
        break;
    }
    case WM_SYSCOMMAND:
        if ((wp & 0xfff0) == SC_MAXIMIZE || (wp & 0xfff0) == SC_SIZE)
            return 0;
        break;
    case WM_DEVICECHANGE:
        if (wp == DBT_DEVICEARRIVAL || wp == DBT_DEVICEREMOVECOMPLETE || wp == DBT_DEVNODES_CHANGED) {
            if (const auto callback = helper.devices_changed_)
                callback();
        }
        break;
    default:
        break;
    }
    return DefSubclassProc(window, msg, wp, lp);
}

}
