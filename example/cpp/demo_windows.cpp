#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "ydi_tts_protocol.hpp"

#include <iostream>
#include <stdexcept>
#include <string_view>
#include <system_error>

namespace {

[[noreturn]] void windows_error(const char* operation)
{
    throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), operation);
}

class SerialPort {
public:
    explicit SerialPort(std::string name)
    {
        if (name.compare(0, 4, "\\\\.\\") != 0)
            name.insert(0, "\\\\.\\");
        handle_ = CreateFileA(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                              OPEN_EXISTING, 0, nullptr);
        if (handle_ == INVALID_HANDLE_VALUE)
            windows_error("CreateFileA");
        try {
            configure();
        } catch (...) {
            CloseHandle(handle_);
            throw;
        }
    }

    ~SerialPort() { CloseHandle(handle_); }
    SerialPort(const SerialPort&) = delete;
    SerialPort& operator=(const SerialPort&) = delete;

    ydi::ResponseParser request(const ydi::Bytes& frame, ydi::ExpectedReply expected, DWORD timeout_ms)
    {
        for (auto now = GetTickCount64(); now < next_write_; now = GetTickCount64())
            Sleep(static_cast<DWORD>(next_write_ - now));
        if (!PurgeComm(handle_, PURGE_RXCLEAR))
            windows_error("PurgeComm");

        const auto deadline = GetTickCount64() + timeout_ms;
        for (std::size_t sent = 0; sent < frame.size();) {
            DWORD written = 0;
            set_timeouts(deadline);
            if (!WriteFile(handle_, frame.data() + sent, static_cast<DWORD>(frame.size() - sent),
                           &written, nullptr))
                windows_error("WriteFile");
            sent += written;
        }

        ydi::ResponseParser parser(expected);
        ydi::Bytes chunk(64);
        while (parser.reply() == ydi::Reply::Pending) {
            chunk.resize(64);
            DWORD received = 0;
            set_timeouts(deadline);
            if (!ReadFile(handle_, chunk.data(), static_cast<DWORD>(chunk.size()), &received, nullptr))
                windows_error("ReadFile");
            chunk.resize(received);
            parser.feed(chunk);
        }
        if (parser.reply() == ydi::Reply::Rejected)
            throw std::runtime_error("Module rejected the request.");
        if (parser.reply() == ydi::Reply::InvalidConfiguration)
            throw std::runtime_error("Module returned an invalid configuration.");
        // Allow one clock tick for the coarse resolution of GetTickCount64.
        next_write_ = GetTickCount64() + ydi::frame_gap_ms + 16;
        return parser;
    }

private:
    void configure()
    {
        DCB settings{};
        settings.DCBlength = sizeof settings;
        if (!GetCommState(handle_, &settings))
            windows_error("GetCommState");
        settings.BaudRate = ydi::baud_rate;
        settings.ByteSize = ydi::data_bits;
        settings.Parity = NOPARITY;
        settings.StopBits = ONESTOPBIT;
        settings.fBinary = TRUE;
        settings.fParity = FALSE;
        settings.fOutxCtsFlow = FALSE;
        settings.fOutxDsrFlow = FALSE;
        settings.fDtrControl = DTR_CONTROL_DISABLE;
        settings.fDsrSensitivity = FALSE;
        settings.fRtsControl = RTS_CONTROL_DISABLE;
        settings.fOutX = FALSE;
        settings.fInX = FALSE;
        settings.fErrorChar = FALSE;
        settings.fNull = FALSE;
        settings.fAbortOnError = FALSE;
        if (!SetCommState(handle_, &settings))
            windows_error("SetCommState");
    }

    void set_timeouts(ULONGLONG deadline)
    {
        const auto now = GetTickCount64();
        if (now >= deadline)
            throw std::runtime_error("Serial request timed out.");
        const auto remaining = static_cast<DWORD>(deadline - now);
        // Return buffered bytes immediately, or wait for the first byte.
        COMMTIMEOUTS timeouts{MAXDWORD, MAXDWORD, remaining, 0, remaining};
        if (!SetCommTimeouts(handle_, &timeouts))
            windows_error("SetCommTimeouts");
    }

    HANDLE handle_ = INVALID_HANDLE_VALUE;
    ULONGLONG next_write_ = 0;
};

ydi::Bytes encode_text(const char* text)
{
    // An encodable GBK string within the byte limit needs at most 500 UTF-16 units.
    wchar_t wide[ydi::max_text_bytes + 1];
    UINT code_page = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    int length = MultiByteToWideChar(code_page, flags, text, -1, nullptr, 0);
    if (length == 0) {
        code_page = CP_ACP;
        flags = 0;
        length = MultiByteToWideChar(code_page, flags, text, -1, nullptr, 0);
    }
    if (length <= 1 || length > ydi::max_text_bytes + 1 ||
        !MultiByteToWideChar(code_page, flags, text, -1, wide, length) ||
        std::wstring_view(wide).find_first_not_of(L" \t\r\n\v\f\u3000") == std::wstring_view::npos)
        return {};

    ydi::Bytes gbk(ydi::max_text_bytes);
    BOOL used_default_char = FALSE;
    const int size = WideCharToMultiByte(936, WC_NO_BEST_FIT_CHARS, wide, length - 1,
                                        reinterpret_cast<char*>(gbk.data()),
                                        static_cast<int>(gbk.size()), nullptr, &used_default_char);
    if (used_default_char)
        return {};
    gbk.resize(static_cast<std::size_t>(size));
    return gbk;
}

void run_demo(SerialPort& port, const ydi::Bytes& text)
{
    using ydi::ExpectedReply;
    std::cout << "Querying module status...\n";
    port.request(ydi::status_query_frame(), ExpectedReply::Acknowledgement, ydi::normal_timeout_ms);
    std::cout << "Connection acknowledged.\n";

    std::cout << "Reading configuration...\n";
    const auto reply = port.request(ydi::read_config_frame(), ExpectedReply::Configuration,
                                    ydi::config_timeout_ms);
    const auto& config = reply.configuration().value();
    std::cout << "Volume " << config.volume << ", speed " << config.speed << ", pitch "
              << config.pitch << ", voice ID " << config.voice_id << ".\n";

    std::cout << "Setting volume with [v6]...\n";
    port.request(ydi::text_frame(ydi::volume_command(2)), ExpectedReply::Acknowledgement,
                 ydi::normal_timeout_ms);
    std::cout << "Volume acknowledged.\n";

    const auto timeout = ydi::speech_timeout_ms(static_cast<std::ptrdiff_t>(text.size()), config.speed);
    std::cout << "Sending GBK speech (" << timeout << " ms timeout)...\n";
    port.request(ydi::text_frame(text), ExpectedReply::Acknowledgement, static_cast<DWORD>(timeout));
    std::cout << "Speech acknowledged.\n";
}

} // namespace

int main(int argc, char** argv)
{
    const bool help = argc == 2 && (std::string_view(argv[1]) == "-h" || std::string_view(argv[1]) == "--help");
    if (help || argc < 2 || argc > 3) {
        (help ? std::cout : std::cerr) << "Usage: " << argv[0] << " <port> [text]\n";
        return help ? 0 : 1;
    }

    try {
        // GBK for the built-in Chinese test phrase.
        const auto text = argc == 3 ? encode_text(argv[2]) :
            ydi::Bytes{0xc4, 0xe3, 0xba, 0xc3, 0xa3, 0xac, 0xb3, 0xa4, 0xb7, 0xe7,
                       0xd3, 0xef, 0xd2, 0xf4, 0xc4, 0xa3, 0xbf, 0xe9, 0xb2, 0xe2,
                       0xca, 0xd4, 0xa1, 0xa3};
        if (text.empty())
            throw std::runtime_error("Text must contain non-blank GBK text within 1..500 bytes.");
        std::cout << "Opening " << argv[1] << " at 115200 / 8N1...\n";
        SerialPort port(argv[1]);
        run_demo(port, text);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
