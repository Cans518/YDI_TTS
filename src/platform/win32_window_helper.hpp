#pragma once

#include "platform/external_url.hpp"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <optional>
#include <string_view>

namespace ydi::win32 {

struct WindowPosition {
    int x;
    int y;
    bool operator==(const WindowPosition&) const = default;
};

[[nodiscard]] WindowPosition clamp_position(WindowPosition requested, const RECT& work_area,
                                            int width, int height) noexcept;
using ydi::is_external_web_url;
[[nodiscard]] bool open_external_url(std::string_view url);
[[nodiscard]] bool is_system_dark_mode();
[[nodiscard]] std::filesystem::path default_preferences_path();

class WindowHelper {
public:
    static constexpr int Width = 560;
    static constexpr int Height = 274;

    explicit WindowHelper(HWND window);
    ~WindowHelper();
    WindowHelper(const WindowHelper&) = delete;
    WindowHelper& operator=(const WindowHelper&) = delete;

    [[nodiscard]] std::optional<WindowPosition> position() const;
    void restore_position(WindowPosition requested);
    void set_always_on_top(bool enabled);
    void set_device_changed(std::function<void()> callback);
    void minimize();

private:
    static LRESULT CALLBACK window_proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    HWND window_;
    HDEVNOTIFY devices_ = nullptr;
    std::function<void()> devices_changed_;
    UINT dpi_;
};

}
