#include "platform/platform_host.hpp"
#include "platform/external_url.hpp"

#include <saucer/modules/stable/webkitgtk.hpp>
#include <gdk/x11/gdkx.h>

namespace ydi::platform {
namespace {

constexpr auto AboveHint = "ydi-keep-above";

void set_x11_above(GtkWidget* widget, bool enabled)
{
    const auto surface = gtk_native_get_surface(GTK_NATIVE(widget));
    if (!surface || !GDK_IS_X11_SURFACE(surface))
        return;

    const auto display = gdk_surface_get_display(surface);
    const auto xdisplay = gdk_x11_display_get_xdisplay(display);
    XEvent event{};
    event.xclient.type = ClientMessage;
    event.xclient.window = gdk_x11_surface_get_xid(surface);
    event.xclient.message_type = gdk_x11_get_xatom_by_name_for_display(display, "_NET_WM_STATE");
    event.xclient.format = 32;
    event.xclient.data.l[0] = enabled ? 1 : 0; // EWMH add or remove.
    event.xclient.data.l[1] = gdk_x11_get_xatom_by_name_for_display(display, "_NET_WM_STATE_ABOVE");
    event.xclient.data.l[3] = 1; // Request from the application.
    XSendEvent(xdisplay, gdk_x11_display_get_xrootwindow(display), False,
        SubstructureRedirectMask | SubstructureNotifyMask, &event);
    XFlush(xdisplay);
}

}

struct WindowHost::Native {
    GtkCssProvider* borderless_style = nullptr;
};

WindowHost::WindowHost(saucer::window& window)
    : window_(window), native_(std::make_unique<Native>()) {}

WindowHost::~WindowHost()
{
    if (const auto style = native_->borderless_style) {
        const auto display = gtk_widget_get_display(GTK_WIDGET(window_.native().window));
        gtk_style_context_remove_provider_for_display(display, GTK_STYLE_PROVIDER(style));
        g_object_unref(style);
    }
}

bool is_system_dark_mode()
{
    return adw_style_manager_get_dark(adw_style_manager_get_default());
}

bool WindowHost::copy_to_clipboard(const std::string& text)
{
    const auto display = gdk_display_get_default();
    if (!display || text.empty())
        return false;
    gdk_clipboard_set_text(gdk_display_get_clipboard(display), text.c_str());
    return true;
}

bool WindowHost::open_external_url(const std::string& url)
{
    if (!is_external_web_url(url))
        return false;
    const auto launcher = gtk_uri_launcher_new(url.c_str());
    gtk_uri_launcher_launch(launcher, window_.native().window, nullptr, nullptr, nullptr);
    g_object_unref(launcher);
    return true;
}

bool WindowHost::has_fixed_size() const
{
    const auto widget = GTK_WIDGET(window_.native().window);
    return gtk_widget_get_mapped(widget) && gtk_widget_get_width(widget) == Width
        && gtk_widget_get_height(widget) == Height;
}

void WindowHost::configure_view(saucer::webview&, const UiDispatcher&)
{
    const auto window = window_.native().window;
    const auto widget = GTK_WIDGET(window);
    // Adwaita's solid CSD padding on uncomposited X11 takes space from the WebView.
    gtk_widget_add_css_class(widget, "ydi-borderless");
    const auto style = gtk_css_provider_new();
    native_->borderless_style = style;
    gtk_css_provider_load_from_string(style, "window.ydi-borderless.solid-csd { padding: 0; }");
    gtk_style_context_add_provider_for_display(gtk_widget_get_display(widget), GTK_STYLE_PROVIDER(style),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);

    g_signal_connect_after(window, "map", G_CALLBACK(+[](GtkWidget* widget, gpointer) {
        if (g_object_get_data(G_OBJECT(widget), AboveHint))
            set_x11_above(widget, true);
    }), nullptr);
    // WebKit schedules layout and animation frames after the widget is mapped.
    window_.show();
}

bool WindowHost::supports_always_on_top() const
{
    const auto display = gtk_widget_get_display(GTK_WIDGET(window_.native().window));
    return GDK_IS_X11_DISPLAY(display);
}

void WindowHost::set_always_on_top(bool enabled)
{
    window_.set_always_on_top(enabled);
    // Saucer's GTK backend leaves this hint to the window manager.
    const auto widget = GTK_WIDGET(window_.native().window);
    g_object_set_data(G_OBJECT(widget), AboveHint, GINT_TO_POINTER(enabled));
    if (gtk_widget_get_mapped(widget))
        set_x11_above(widget, enabled);
}
std::optional<WindowHost::Position> WindowHost::position() const { return {}; }
void WindowHost::restore_position(Position) {}
void WindowHost::apply_icon(const saucer::stash&) {}
void WindowHost::set_will_terminate(std::function<void()>) {}

bool WindowHost::defer_close_for_warning(std::string_view message, std::function<void()> acknowledged)
{
    auto callback = std::make_unique<std::function<void()>>(std::move(acknowledged));
    const auto alert = gtk_alert_dialog_new("%s", std::string(message).c_str());
    gtk_alert_dialog_set_modal(alert, TRUE);
    gtk_alert_dialog_choose(alert, window_.native().window, nullptr, +[](GObject* source, GAsyncResult* result,
        gpointer data) {
        const std::unique_ptr<std::function<void()>> done(static_cast<std::function<void()>*>(data));
        gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), result, nullptr);
        (*done)();
    }, callback.release());
    g_object_unref(alert);
    return true;
}

}
