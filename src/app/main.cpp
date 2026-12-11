#include <cxxopts.hpp>

#include "app/bridge_state.hpp"
#include "app/saucer_host.hpp"
#include "platform/win32_detail.hpp"

#include <shellapi.h>
#include <wil/resource.h>

#include <algorithm>
#include <array>
#include <vector>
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

constexpr std::array<std::string_view, 10> DemoStates{
    "ready", "connected", "read-config", "speech-wait", "sound-drawer", "frame-drawer",
    "phrases-popover", "dark-connected", "dark-sound-drawer", "context-menu"
};

#ifdef YDI_DEFAULT_MOCK
constexpr auto DefaultMock = "true";
#else
constexpr auto DefaultMock = "false";
#endif

}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    try {
        int count = 0;
        const auto args = CommandLineToArgvW(GetCommandLineW(), &count);
        if (!args)
            return 2;
        const wil::unique_hlocal_ptr<wchar_t*> arguments(args);
        std::vector<std::string> utf8_args;
        utf8_args.reserve(count);
        for (int i = 0; i < count; ++i) {
            auto arg = ydi::win32::detail::utf8(args[i]);
            if (arg.empty() && *args[i])
                return 2;
            utf8_args.push_back(std::move(arg));
        }
        std::vector<const char*> argv;
        argv.reserve(utf8_args.size() + 1);
        for (const auto& arg : utf8_args)
            argv.push_back(arg.c_str());
        argv.push_back(nullptr);

        cxxopts::Options cli("YDI_TTS");
        cli.add_options()
            ("help", "Show help")
            ("version", "Print the application version")
            ("smoke-test", "Verify the embedded WebView")
            ("mock", "Use interactive virtual serial ports", cxxopts::value<bool>()->default_value(DefaultMock))
            ("demo-state", "Show a demo state", cxxopts::value<std::string>(), "state")
            ("screenshot", "Save a screenshot", cxxopts::value<std::string>(), "path.png");
        const auto parsed = cli.parse(count, argv.data());
        if (parsed.count("help")) {
            console_output(cli.help() + "\r\n"
                "Demo states: ready, connected, read-config, speech-wait, sound-drawer, "
                "frame-drawer, phrases-popover, dark-connected, dark-sound-drawer, context-menu\r\n");
            return 0;
        }
        if (parsed.count("version")) {
            console_output("YDI_TTS " + std::string(ydi::app::Version) + "\r\n");
            return 0;
        }

        ydi::app::HostOptions options;
        options.smoke_test = parsed["smoke-test"].as<bool>();
        options.mock_mode = parsed["mock"].as<bool>();
        if (parsed.count("demo-state")) {
            options.demo_state = parsed["demo-state"].as<std::string>();
            if (!std::ranges::contains(DemoStates, options.demo_state))
                throw cxxopts::exceptions::parsing("Unknown demo state");
        }
        if (parsed.count("screenshot")) {
            const auto& path = parsed["screenshot"].as<std::string>();
            if (path.empty())
                throw cxxopts::exceptions::parsing("Empty screenshot path");
            options.screenshot = ydi::win32::detail::widen(path);
        }
        if (!parsed.unmatched().empty())
            throw cxxopts::exceptions::parsing("Unknown argument");
        return ydi::app::run_host(options);
    } catch (const cxxopts::exceptions::exception& exception) {
        console_output(std::string(exception.what()) + ". Run --help.\r\n");
        return 2;
    } catch (const std::exception& exception) {
        console_output(std::string(exception.what()) + "\r\n");
        return 1;
    }
}
