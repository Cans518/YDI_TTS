#include "platform/platform_host.hpp"
#include "platform/external_url.hpp"

#include <saucer/icon.hpp>
#include <saucer/modules/stable/webkit.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace ydi::platform {
namespace {
NSString* native_text(std::string_view text)
{
    return [[NSString alloc] initWithBytes:text.data() length:text.size() encoding:NSUTF8StringEncoding];
}
}

bool is_system_dark_mode()
{
    return [[NSApp.effectiveAppearance bestMatchFromAppearancesWithNames:
        @[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]] isEqualToString:NSAppearanceNameDarkAqua];
}

bool WindowHost::copy_to_clipboard(const std::string& text)
{
    const auto value = native_text(text);
    if (!value.length)
        return false;
    const auto clipboard = [NSPasteboard generalPasteboard];
    [clipboard clearContents];
    return [clipboard setString:value forType:NSPasteboardTypeString];
}

bool WindowHost::open_external_url(const std::string& url)
{
    if (!is_external_web_url(url))
        return false;
    const auto target = [NSURL URLWithString:native_text(url)];
    return target && [[NSWorkspace sharedWorkspace] openURL:target];
}

void WindowHost::configure_view(saucer::webview&, const UiDispatcher&)
{
    window_.show();
}

void WindowHost::set_always_on_top(bool enabled)
{
    window_.native().window.level = enabled ? NSFloatingWindowLevel : NSNormalWindowLevel;
}

bool WindowHost::has_fixed_size() const
{
    const auto size = window_.size();
    return window_.visible() && size.w == Width && size.h == Height;
}

std::optional<WindowHost::Position> WindowHost::position() const
{
    const auto pos = window_.position();
    return Position{pos.x, pos.y};
}

void WindowHost::restore_position(Position requested)
{
    const auto size = window_.native().window.frame.size;
    auto distance = std::numeric_limits<double>::infinity();
    auto target = saucer::position{requested.x, requested.y};
    for (NSScreen* screen in NSScreen.screens) {
        const auto area = screen.visibleFrame;
        const auto left = static_cast<int>(std::ceil(NSMinX(area)));
        const auto bottom = static_cast<int>(std::ceil(NSMinY(area)));
        const auto right = std::max(left, static_cast<int>(std::floor(NSMaxX(area) - size.width)));
        const auto top = std::max(bottom, static_cast<int>(std::floor(NSMaxY(area) - size.height)));
        const auto x = std::clamp(requested.x, left, right);
        const auto y = std::clamp(requested.y, bottom, top);
        const auto offset = std::hypot(static_cast<double>(x) - requested.x, static_cast<double>(y) - requested.y);
        if (offset < distance) {
            distance = offset;
            target = {x, y};
        }
    }
    window_.set_position(target);
}

void WindowHost::apply_icon(const saucer::stash& data)
{
    if (const auto icon = saucer::icon::from(data))
        window_.set_icon(*icon);
}

void WindowHost::show_warning(std::string_view message)
{
    const auto alert = [[NSAlert alloc] init];
    alert.alertStyle = NSAlertStyleWarning;
    alert.messageText = @"长风 TTS";
    alert.informativeText = native_text(message);
    [alert runModal];
}

}
