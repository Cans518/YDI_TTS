#include "window.hpp"
#include <glib-unix.h>
#include <webkit2/webkit2.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <utility>

static GtkWindow* win;
static WebKitWebView* view;
static std::string entry;
static desktop::SerialWatch watched;
static guint serial_source, timer_source;
static std::optional<std::int64_t> armed_deadline;

static void remove_source(guint& source)
{
    if (source) g_source_remove(std::exchange(source, 0));
}

void desktop::post(std::function<void()> task)
{
    g_idle_add_full(G_PRIORITY_DEFAULT, [](gpointer data) -> gboolean {
        (*static_cast<std::function<void()>*>(data))();
        return G_SOURCE_REMOVE;
    }, new std::function<void()>(std::move(task)), [](gpointer data) {
        delete static_cast<std::function<void()>*>(data);
    });
}

void desktop::update_event_sources()
{
    const auto next = serial_watch();
    if (watched != next) {
        remove_source(serial_source);
        watched = next;
        if (next.fd >= 0) {
            const auto events = static_cast<GIOCondition>(G_IO_IN | G_IO_ERR | G_IO_HUP | G_IO_NVAL
                                                        | (next.writable ? G_IO_OUT : 0));
            serial_source = g_unix_fd_add(next.fd, events, [](gint, GIOCondition, gpointer) -> gboolean {
                serial_io();
                return G_SOURCE_CONTINUE;
            }, nullptr);
        }
    }
    const auto deadline = next_deadline_ms();
    if (deadline == armed_deadline) return;
    remove_source(timer_source);
    armed_deadline = deadline;
    if (deadline) {
        const auto delay = std::max<std::int64_t>(0, *deadline - monotonic_now_ms());
        timer_source = g_timeout_add(static_cast<guint>(delay), [](gpointer) -> gboolean {
            timer_source = 0;
            armed_deadline.reset();
            timer_due();
            return G_SOURCE_REMOVE;
        }, nullptr);
    }
}

static gboolean load_failed(WebKitWebView*, WebKitLoadEvent, gchar* uri, GError* error, gpointer)
{
    if (g_error_matches(error, WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_CANCELLED) ||
        g_error_matches(error, WEBKIT_POLICY_ERROR, WEBKIT_POLICY_ERROR_FRAME_LOAD_INTERRUPTED_BY_POLICY_CHANGE))
        return TRUE;
    std::fprintf(stderr, "WebView load failed for %s: %s\n", uri, error->message);
    std::exit(EXIT_FAILURE);
}

static gboolean restrict_navigation(WebKitWebView*, WebKitPolicyDecision* decision,
                                    WebKitPolicyDecisionType type, gpointer)
{
    if (type == WEBKIT_POLICY_DECISION_TYPE_RESPONSE) return FALSE;
    if (type == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION) {
        auto action = webkit_navigation_policy_decision_get_navigation_action(
            WEBKIT_NAVIGATION_POLICY_DECISION(decision));
        auto request = webkit_navigation_action_get_request(action);
        auto uri = webkit_uri_request_get_uri(request);
        if (uri && entry == uri) return FALSE;
    }
    webkit_policy_decision_ignore(decision);
    return TRUE;
}
void desktop::eval(const std::string& js)
{
    webkit_web_view_evaluate_javascript(view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
}
void desktop::action(const std::string& m, const std::string& text)
{
    if (m == "pin") gtk_window_set_keep_above(win, text == "1");
    if (m == "copy") gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), text.c_str(), -1);
    if (m == "open_external_url") gtk_show_uri_on_window(win, text.c_str(), GDK_CURRENT_TIME, nullptr);
    if (m == "minimize_window") gtk_window_iconify(win);
    if (m == "close_app") gtk_main_quit();
    if (m == "start_window_drag") {
        int x, y;
        auto seat = gdk_display_get_default_seat(gdk_display_get_default());
        gdk_device_get_position(gdk_seat_get_pointer(seat), nullptr, &x, &y);
        gtk_window_begin_move_drag(win, 1, x, y, GDK_CURRENT_TIME);
    }
}
static void receive(WebKitUserContentManager*, WebKitJavascriptResult* result, gpointer)
{
    auto json = jsc_value_to_string(webkit_javascript_result_get_js_value(result));
    if (!json) return;
    desktop::message(json);
    g_free(json);
}
int main(int argc, char** argv)
{
    gtk_init(&argc, &argv);
    win = GTK_WINDOW(gtk_window_new(GTK_WINDOW_TOPLEVEL));
    gtk_window_set_title(win, "长风 TTS");
    gtk_window_set_decorated(win, FALSE);
    gtk_window_set_resizable(win, FALSE);
    view = WEBKIT_WEB_VIEW(webkit_web_view_new());
    gtk_widget_set_size_request(GTK_WIDGET(view), 560, 274);
    gtk_container_add(GTK_CONTAINER(win), GTK_WIDGET(view));
    auto manager = webkit_web_view_get_user_content_manager(view);
    g_signal_connect(manager, "script-message-received::ydi", G_CALLBACK(receive), nullptr);
    webkit_user_content_manager_register_script_message_handler(manager, "ydi");
    g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), nullptr);
    desktop::init(argc, argv);
    auto path = std::filesystem::canonical("/proc/self/exe").parent_path() / "ui/index.html";
    auto uri = g_filename_to_uri(path.c_str(), nullptr, nullptr);
    if (!uri) {
        std::fputs("Could not resolve the WebView entry URI\n", stderr);
        return EXIT_FAILURE;
    }
    entry = uri;
    g_signal_connect(view, "decide-policy", G_CALLBACK(restrict_navigation), nullptr);
    g_signal_connect(view, "load-failed", G_CALLBACK(load_failed), nullptr);
    webkit_web_view_load_uri(view, uri);
    g_free(uri);
    gtk_widget_show_all(GTK_WIDGET(win));
    desktop::update_event_sources();
    const auto port_timer = g_timeout_add(2500, [](gpointer) -> gboolean {
        desktop::refresh_ports();
        return G_SOURCE_CONTINUE;
    }, nullptr);
    gtk_main();
    g_source_remove(port_timer);
    remove_source(serial_source);
    remove_source(timer_source);
    desktop::shutdown();
    return desktop::exit_code();
}
