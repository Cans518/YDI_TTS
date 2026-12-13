#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#include <dispatch/dispatch.h>
#include "window.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

static void load_failed(NSError* error)
{
    if ([error.domain isEqualToString:NSURLErrorDomain] && error.code == NSURLErrorCancelled)
        return;
    const auto detail = error.localizedDescription.UTF8String;
    std::fprintf(stderr, "WebView load failed: %s\n", detail ? detail : "unknown error");
    std::exit(EXIT_FAILURE);
}

@interface Window : NSWindow
@end
@implementation Window
- (BOOL)canBecomeKeyWindow { return YES; }
@end

static void stop_app()
{
    [NSApp stop:nil];
    // WebKit callbacks may arrive outside NSEvent dispatch.
    [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint
        modifierFlags:0 timestamp:0 windowNumber:0 context:nil subtype:0 data1:0 data2:0] atStart:NO];
}

@interface Handler : NSObject <WKScriptMessageHandler, WKNavigationDelegate, NSApplicationDelegate, NSWindowDelegate>
@property(nonatomic, copy) NSURL* entry;
@end
@implementation Handler
- (void)webView:(WKWebView*)webView decidePolicyForNavigationAction:(WKNavigationAction*)action
    decisionHandler:(void (^)(WKNavigationActionPolicy))decide
{
    NSURL* url = action.request.URL;
    BOOL local = url.isFileURL && [url.path.stringByResolvingSymlinksInPath
        isEqualToString:self.entry.path.stringByResolvingSymlinksInPath];
    if (!local) NSLog(@"Blocked navigation to %@", url);
    decide(local ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel);
}
- (void)userContentController:(WKUserContentController*)controller didReceiveScriptMessage:(WKScriptMessage*)message
{
    if (message.frameInfo.mainFrame && [message.body isKindOfClass:NSString.class])
        if (const auto json = [(NSString*)message.body UTF8String])
            desktop::message(json);
}
- (void)webView:(WKWebView*)webView didFailNavigation:(WKNavigation*)navigation withError:(NSError*)error
{
    load_failed(error);
}
- (void)webView:(WKWebView*)webView didFailProvisionalNavigation:(WKNavigation*)navigation withError:(NSError*)error
{
    load_failed(error);
}
- (void)applicationWillTerminate:(NSNotification*)notification
{
    desktop::shutdown();
}
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)sender
{
    if (desktop::exit_code() == EXIT_SUCCESS) return NSTerminateNow;
    stop_app();
    return NSTerminateCancel;
}
- (void)windowWillClose:(NSNotification*)notification
{
    stop_app();
}
@end

static Window* win;
static WKWebView* view;
static dispatch_source_t read_source, write_source;
static NSTimer* timer_source;
static desktop::SerialWatch watched;
static std::optional<std::int64_t> armed_deadline;

void desktop::post(std::function<void()> task)
{
    dispatch_async(dispatch_get_main_queue(), ^{ task(); });
}

static dispatch_source_t watch_fd(desktop::SerialWatch watch, bool write)
{
    // Dispatch owns the duplicate until cancellation finishes, even after the serial port closes.
    const int fd = fcntl(watch.fd, F_DUPFD_CLOEXEC, 0);
    if (fd < 0) {
        desktop::serial_watch_failed(std::strerror(errno));
        return nullptr;
    }
    auto source = dispatch_source_create(write ? DISPATCH_SOURCE_TYPE_WRITE : DISPATCH_SOURCE_TYPE_READ,
                                         static_cast<uintptr_t>(fd), 0, dispatch_get_main_queue());
    if (!source) {
        close(fd);
        desktop::serial_watch_failed("Could not create a serial dispatch source");
        return nullptr;
    }
    dispatch_source_set_cancel_handler(source, ^{ close(fd); });
    dispatch_source_set_event_handler(source, ^{
        const auto active = desktop::serial_watch();
        if (active.fd == watch.fd && active.generation == watch.generation && (!write || active.writable))
            desktop::serial_io();
    });
    dispatch_activate(source);
    return source;
}

void desktop::update_event_sources()
{
    const auto next = serial_watch();
    if (next.fd != watched.fd || next.generation != watched.generation) {
        if (read_source) dispatch_source_cancel(read_source);
        if (write_source) dispatch_source_cancel(write_source);
        read_source = write_source = nullptr;
    }
    if (next.fd >= 0 && !read_source) read_source = watch_fd(next, false);
    if (read_source && next.writable && !write_source) {
        write_source = watch_fd(next, true);
    } else if (!next.writable && write_source) {
        dispatch_source_cancel(write_source);
        write_source = nullptr;
    }
    watched = serial_watch();
    if (watched.fd < 0 && read_source) {
        dispatch_source_cancel(read_source);
        read_source = nullptr;
    }

    const auto deadline = next_deadline_ms();
    if (deadline == armed_deadline) return;
    [timer_source invalidate];
    timer_source = nil;
    armed_deadline = deadline;
    if (deadline) {
        const auto delay = std::max<std::int64_t>(0, *deadline - monotonic_now_ms());
        timer_source = [NSTimer timerWithTimeInterval:static_cast<double>(delay) / 1000.0
            repeats:NO block:^(NSTimer*) {
                timer_source = nil;
                armed_deadline.reset();
                timer_due();
            }];
        [NSRunLoop.mainRunLoop addTimer:timer_source forMode:NSRunLoopCommonModes];
    }
}

void desktop::eval(const std::string& js)
{
    [view evaluateJavaScript:[NSString stringWithUTF8String:js.c_str()] completionHandler:nil];
}
void desktop::action(const std::string& m, const std::string& text)
{
    NSString* value = [NSString stringWithUTF8String:text.c_str()];
    if (m == "pin") win.level = text == "1" ? NSFloatingWindowLevel : NSNormalWindowLevel;
    if (m == "copy") {
        [NSPasteboard.generalPasteboard clearContents];
        [NSPasteboard.generalPasteboard setString:value forType:NSPasteboardTypeString];
    }
    if (m == "open_external_url") [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:value]];
    if (m == "minimize_window") [win miniaturize:nil];
    if (m == "close_app") stop_app();
    if (m == "start_window_drag" && NSApp.currentEvent.type == NSEventTypeLeftMouseDown)
        [win performWindowDragWithEvent:NSApp.currentEvent];
}
int main(int argc, char** argv)
{
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        auto frame = NSMakeRect(0, 0, 560, 274);
        win = [[Window alloc] initWithContentRect:frame styleMask:NSWindowStyleMaskBorderless
            backing:NSBackingStoreBuffered defer:NO];
        auto config = [WKWebViewConfiguration new];
        auto handler = [Handler new];
        NSApp.delegate = handler;
        win.delegate = handler;
        [config.userContentController addScriptMessageHandler:handler name:@"ydi"];
        view = [[WKWebView alloc] initWithFrame:frame configuration:config];
        view.navigationDelegate = handler;
        win.contentView = view;
        win.title = @"长风 TTS";
        [win center];
        desktop::init(argc, argv);
        auto dir = [NSBundle.mainBundle.resourceURL URLByAppendingPathComponent:@"ui"];
        handler.entry = [dir URLByAppendingPathComponent:@"index.html"];
        [view loadFileURL:handler.entry allowingReadAccessToURL:dir];
        [win makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
        auto port_timer = [NSTimer timerWithTimeInterval:2.5 repeats:YES block:^(NSTimer*) {
            desktop::refresh_ports();
        }];
        [NSRunLoop.mainRunLoop addTimer:port_timer forMode:NSRunLoopCommonModes];
        desktop::update_event_sources();
        [NSApp run];
        [port_timer invalidate];
        [timer_source invalidate];
        if (read_source) dispatch_source_cancel(read_source);
        if (write_source) dispatch_source_cancel(write_source);
        desktop::shutdown();
    }
    return desktop::exit_code();
}
