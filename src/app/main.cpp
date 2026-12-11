#include "app/bridge_state.hpp"
#include "app/saucer_host.hpp"
#include "platform/win32_detail.hpp"

#include <shellapi.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <stdexcept>

namespace {

void console_output(std::string_view message)
{
    // A GUI-subsystem executable can still inherit redirected stdout.
    auto output = GetStdHandle(STD_OUTPUT_HANDLE);
    if ((!output || output == INVALID_HANDLE_VALUE) && AttachConsole(ATTACH_PARENT_PROCESS))
        output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!output || output == INVALID_HANDLE_VALUE)
        return;
    DWORD written = 0;
    DWORD mode = 0;
    if (GetConsoleMode(output, &mode)) {
        const auto wide = ydi::win32::detail::widen(message);
        WriteConsoleW(output, wide.data(), static_cast<DWORD>(wide.size()), &written, nullptr);
    } else {
        WriteFile(output, message.data(), static_cast<DWORD>(message.size()), &written, nullptr);
    }
}

constexpr std::array<std::string_view, 9> DemoStates{
    "ready", "connected", "read-config", "speech-wait", "sound-drawer", "frame-drawer",
    "dark-connected", "dark-sound-drawer", "context-menu"
};

}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    try {
        int count = 0;
        const auto args = CommandLineToArgvW(GetCommandLineW(), &count);
        if (!args)
            return 2;
        const std::unique_ptr<wchar_t*, decltype(&LocalFree)> arguments(args, LocalFree);
        ydi::app::HostOptions options;
        for (int i = 1; i < count; ++i) {
            const std::wstring_view arg(args[i]);
            if (arg == L"--help") {
                console_output("YDI_TTS [--help] [--version] [--smoke-test] [--demo-state=<state>] "
                               "[--screenshot=<path.png>]\r\n"
                               "Demo states: ready, connected, read-config, speech-wait, sound-drawer, "
                               "frame-drawer, dark-connected, dark-sound-drawer, context-menu\r\n");
                return 0;
            }
            if (arg == L"--version") {
                console_output("YDI_TTS " + std::string(ydi::app::Version) + "\r\n");
                return 0;
            }
            if (arg == L"--smoke-test") {
                options.smoke_test = true;
            } else if (arg.starts_with(L"--demo-state=")) {
                options.demo_state = ydi::win32::detail::utf8(arg.substr(13));
                if (std::ranges::find(DemoStates, options.demo_state) == DemoStates.end()) {
                    console_output("Unknown demo state. Run --help.\r\n");
                    return 2;
                }
            } else if (arg.starts_with(L"--screenshot=") && arg.size() > 13) {
                options.screenshot = arg.substr(13);
            } else {
                console_output("Unknown argument. Run --help.\r\n");
                return 2;
            }
        }
        return ydi::app::run_host(options);
    } catch (const std::exception& exception) {
        console_output(std::string(exception.what()) + "\r\n");
        return 1;
    }
}
