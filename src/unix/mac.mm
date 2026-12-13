#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#include "window.hpp"
#include <cstdio>
#include <cstdlib>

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

@interface Handler : NSObject <WKScriptMessageHandler, WKNavigationDelegate>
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
@end

static Window* win;
static WKWebView* view;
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
    if (m == "close_app") [NSApp terminate:nil];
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
        [NSTimer scheduledTimerWithTimeInterval:0.01 repeats:YES block:^(NSTimer*) { desktop::tick(); }];
        [NSApp run];
    }
}
