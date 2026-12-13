#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#ifdef _MSC_VER
#pragma comment(lib, "shell32.lib")
#endif

#include "ydi_tts_protocol.h"

#include <stdio.h>
#include <wchar.h>

typedef struct {
    HANDLE handle;
    ULONGLONG next_write;
} SerialPort;

static int windows_error(const char *operation)
{
    fprintf(stderr, "%s failed (Win32 error %lu).\n", operation, (unsigned long)GetLastError());
    return 0;
}

static int open_port(SerialPort *port, const wchar_t *name)
{
    wchar_t path[MAX_PATH];
    const wchar_t prefix[] = L"\\\\.\\";
    const size_t prefix_length = sizeof prefix / sizeof prefix[0] - 1;
    if (wcsncmp(name, prefix, prefix_length) != 0) {
        const size_t length = wcslen(name);
        if (prefix_length + length >= MAX_PATH) {
            fputs("Serial port name is too long.\n", stderr);
            return 0;
        }
        wmemcpy(path, prefix, prefix_length);
        wmemcpy(path + prefix_length, name, length + 1);
        name = path;
    }
    port->handle = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (port->handle == INVALID_HANDLE_VALUE)
        return windows_error("CreateFileW");

    DCB settings = {0};
    settings.DCBlength = sizeof settings;
    if (!GetCommState(port->handle, &settings))
        return windows_error("GetCommState");
    settings.BaudRate = YDI_BAUD_RATE;
    settings.ByteSize = YDI_DATA_BITS;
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
    if (!SetCommState(port->handle, &settings))
        return windows_error("SetCommState");
    return 1;
}

static int set_timeouts(HANDLE handle, ULONGLONG deadline)
{
    const ULONGLONG now = GetTickCount64();
    if (now >= deadline) {
        fputs("Serial request timed out.\n", stderr);
        return 0;
    }
    const DWORD remaining = (DWORD)(deadline - now);
    /* Return buffered bytes immediately, or wait for the first byte. */
    COMMTIMEOUTS timeouts = {MAXDWORD, MAXDWORD, remaining, 0, remaining};
    if (!SetCommTimeouts(handle, &timeouts))
        return windows_error("SetCommTimeouts");
    return 1;
}

static int request(SerialPort *port, const uint8_t *frame, size_t size,
                   DWORD timeout_ms, int expect_config, YdiResponseParser *parser)
{
    for (ULONGLONG now = GetTickCount64(); now < port->next_write; now = GetTickCount64())
        Sleep((DWORD)(port->next_write - now));
    if (!PurgeComm(port->handle, PURGE_RXCLEAR))
        return windows_error("PurgeComm");

    const ULONGLONG deadline = GetTickCount64() + timeout_ms;
    for (size_t sent = 0; sent < size;) {
        DWORD written = 0;
        if (!set_timeouts(port->handle, deadline))
            return 0;
        if (!WriteFile(port->handle, frame + sent, (DWORD)(size - sent), &written, NULL))
            return windows_error("WriteFile");
        sent += written;
    }

    ydi_response_init(parser, expect_config);
    while (parser->reply == YDI_PENDING) {
        uint8_t chunk[64];
        DWORD received = 0;
        if (!set_timeouts(port->handle, deadline))
            return 0;
        if (!ReadFile(port->handle, chunk, sizeof chunk, &received, NULL))
            return windows_error("ReadFile");
        ydi_response_feed(parser, chunk, received);
    }
    if (parser->reply != (expect_config ? YDI_CONFIGURATION : YDI_ACKNOWLEDGED)) {
        fputs(parser->reply == YDI_REJECTED ? "Module rejected the request.\n" :
                                             "Module returned an invalid configuration.\n", stderr);
        return 0;
    }
    /* Allow one clock tick for the coarse resolution of GetTickCount64. */
    port->next_write = GetTickCount64() + YDI_FRAME_GAP_MS + 16;
    return 1;
}

static size_t encode_text(const wchar_t *text, uint8_t *gbk)
{
    /* An encodable GBK string within the byte limit needs at most 500 UTF-16 units. */
    const size_t length = wcslen(text);
    if (length > YDI_MAX_TEXT_BYTES || wcsspn(text, L" \t\r\n\v\f\u3000") == length)
        return 0;

    BOOL used_default_char = FALSE;
    const int size = WideCharToMultiByte(936, WC_NO_BEST_FIT_CHARS, text, (int)length,
                                        (char *)gbk, YDI_MAX_TEXT_BYTES, NULL, &used_default_char);
    return used_default_char ? 0 : (size_t)size;
}

static int run_demo(SerialPort *port, const uint8_t *text, size_t text_size)
{
    YdiResponseParser parser;
    puts("Querying module status...");
    if (!request(port, ydi_status_query_frame, sizeof ydi_status_query_frame,
                 YDI_NORMAL_TIMEOUT_MS, 0, &parser))
        return 0;
    puts("Connection acknowledged.");

    puts("Reading configuration...");
    if (!request(port, ydi_read_config_frame, sizeof ydi_read_config_frame,
                 YDI_CONFIG_TIMEOUT_MS, 1, &parser))
        return 0;
    const YdiConfiguration config = parser.config;
    printf("Volume %u, speed %u, pitch %u, voice ID %u.\n", (unsigned)config.volume,
           (unsigned)config.speed, (unsigned)config.pitch, (unsigned)config.voice_id);

    uint8_t tag[5], frame[YDI_MAX_FRAME_BYTES];
    const size_t tag_size = ydi_volume_command(2, tag, sizeof tag);
    size_t size = ydi_text_frame(tag, tag_size, frame, sizeof frame);
    puts("Setting volume with [v6]...");
    if (!request(port, frame, size, YDI_NORMAL_TIMEOUT_MS, 0, &parser))
        return 0;
    puts("Volume acknowledged.");

    size = ydi_text_frame(text, text_size, frame, sizeof frame);
    const DWORD timeout = ydi_speech_timeout_ms((int32_t)text_size, config.speed);
    printf("Sending GBK speech (%lu ms timeout)...\n", (unsigned long)timeout);
    if (!request(port, frame, size, timeout, 0, &parser))
        return 0;
    puts("Speech acknowledged.");
    return 1;
}

static int run_command(int argc, wchar_t **argv)
{
    const int help = argc == 2 && (wcscmp(argv[1], L"-h") == 0 || wcscmp(argv[1], L"--help") == 0);
    if (help || argc < 2 || argc > 3) {
        fputs("Usage: <program> <port> [text]\n", help ? stdout : stderr);
        return help ? 0 : 1;
    }

    /* GBK for the built-in Chinese test phrase. */
    const uint8_t default_text[] = {0xc4, 0xe3, 0xba, 0xc3, 0xa3, 0xac, 0xb3, 0xa4, 0xb7, 0xe7,
                                    0xd3, 0xef, 0xd2, 0xf4, 0xc4, 0xa3, 0xbf, 0xe9, 0xb2, 0xe2,
                                    0xca, 0xd4, 0xa1, 0xa3};
    uint8_t gbk[YDI_MAX_TEXT_BYTES];
    const uint8_t *text = argc == 3 ? gbk : default_text;
    const size_t text_size = argc == 3 ? encode_text(argv[2], gbk) : sizeof default_text;
    if (text_size == 0) {
        fputs("Text must contain non-blank GBK text within 1..500 bytes.\n", stderr);
        return 1;
    }

    SerialPort port = {INVALID_HANDLE_VALUE, 0};
    puts("Opening serial port at 115200 / 8N1...");
    const int success = open_port(&port, argv[1]) && run_demo(&port, text, text_size);
    if (port.handle != INVALID_HANDLE_VALUE)
        CloseHandle(port.handle);
    return success ? 0 : 1;
}

int main(void)
{
    int argc;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) {
        windows_error("CommandLineToArgvW");
        return 1;
    }
    const int result = run_command(argc, argv);
    LocalFree(argv);
    return result;
}
