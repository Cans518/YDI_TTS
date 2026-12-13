#include "platform/platform_host.hpp"

#include "platform/win32_detail.hpp"
#include "platform/win32_port_enumerator.hpp"
#include "platform/win32_serial_port.hpp"
#include "platform/win32_window_helper.hpp"

#include <objidl.h>
#include <propidl.h>
#include <shlwapi.h>
#include <wrl.h>
#include <saucer/modules/stable/webview2.hpp>

#include <cstring>

namespace ydi::platform {

std::filesystem::path default_preferences_path() { return win32::default_preferences_path(); }
bool is_system_dark_mode() { return win32::is_system_dark_mode(); }
std::string process_id() { return std::to_string(GetCurrentProcessId()); }

std::shared_ptr<ISerialTransport> make_serial_port(const UiDispatcher& dispatch)
{
    return std::make_shared<win32::SerialPort>(dispatch);
}

std::optional<std::vector<PortInfo>> enumerate_serial_ports(bool include_bluetooth)
{
    return win32::enumerate_serial_ports(include_bluetooth);
}

struct WindowHost::Native {
    win32::WindowHelper window;
    Microsoft::WRL::ComPtr<ICoreWebView2Controller3> controller;
};

WindowHost::WindowHost(saucer::window& window)
    : window_(window), native_(new Native{win32::WindowHelper(window.native().hwnd), {}})
{
    static_assert(Width == win32::WindowHelper::Width && Height == win32::WindowHelper::Height);
}

WindowHost::~WindowHost() = default;

void WindowHost::configure_view(saucer::webview& view, const UiDispatcher& dispatch)
{
    const auto browser = view.native().controller;
    if (SUCCEEDED(browser->QueryInterface(IID_PPV_ARGS(&native_->controller)))) {
        native_->controller->put_ShouldDetectMonitorScaleChanges(FALSE);
        native_->controller->put_BoundsMode(COREWEBVIEW2_BOUNDS_MODE_USE_RAW_PIXELS);
    }
    const auto sync_viewport = [this, browser] {
        const auto hwnd = window_.native().hwnd;
        RECT client{};
        if (IsIconic(hwnd) || !GetClientRect(hwnd, &client))
            return;
        if (native_->controller) {
            // Chromium's automatic scale can include a system text-scale factor.
            native_->controller->put_RasterizationScale(static_cast<double>(GetDpiForWindow(hwnd)) / 96.0);
        }
        browser->put_Bounds(client);
    };
    sync_viewport();
    window_.on<saucer::window::event::resize>([dispatch, sync_viewport](int, int) {
        dispatch(sync_viewport);
    });
}

bool WindowHost::has_fixed_size() const
{
    const auto hwnd = window_.native().hwnd;
    const auto dpi = static_cast<int>(GetDpiForWindow(hwnd));
    RECT rect{};
    return IsWindowVisible(hwnd) && GetClientRect(hwnd, &rect)
        && rect.right == MulDiv(Width, dpi, 96) && rect.bottom == MulDiv(Height, dpi, 96);
}

std::optional<WindowHost::Position> WindowHost::position() const
{
    if (const auto pos = native_->window.position())
        return Position{pos->x, pos->y};
    return {};
}

void WindowHost::restore_position(Position requested) { native_->window.restore_position({requested.x, requested.y}); }
bool WindowHost::supports_always_on_top() const { return true; }
void WindowHost::set_always_on_top(bool enabled) { native_->window.set_always_on_top(enabled); }
void WindowHost::set_device_changed(std::function<void()> callback) { native_->window.set_device_changed(std::move(callback)); }
void WindowHost::set_will_terminate(std::function<void()>) {}
void WindowHost::minimize() { native_->window.minimize(); }
void WindowHost::apply_icon(const saucer::stash&) {}

bool WindowHost::defer_close_for_warning(std::string_view message, std::function<void()>)
{
    MessageBoxW(window_.native().hwnd, win32::detail::widen(message).c_str(), L"长风 TTS", MB_OK | MB_ICONWARNING);
    return false;
}

bool WindowHost::copy_to_clipboard(const std::string& utf8)
{
    const auto text = win32::detail::widen(utf8);
    if (text.empty())
        return false;
    const auto size = (text.size() + 1) * sizeof(wchar_t);
    auto data = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!data)
        return false;
    const auto buffer = GlobalLock(data);
    bool copied = false;
    if (buffer) {
        std::memcpy(buffer, text.c_str(), size);
        GlobalUnlock(data);
        if (OpenClipboard(window_.native().hwnd)) {
            copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, data);
            CloseClipboard();
        }
    }
    if (!copied)
        GlobalFree(data);
    return copied;
}

bool WindowHost::open_external_url(const std::string& url) { return win32::open_external_url(url); }

}
