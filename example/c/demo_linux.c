#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L

#include "ydi_tts_protocol.h"

#include <errno.h>
#include <fcntl.h>
#include <iconv.h>
#include <inttypes.h>
#include <poll.h>
#include <stdio.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

enum { NS_PER_MS = 1000000, NS_PER_SECOND = 1000000000 };

typedef struct {
    int fd;
    int64_t next_write;
} SerialPort;

static int open_port(SerialPort *port, const char *name)
{
    port->fd = open(name, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (port->fd == -1) {
        perror("open");
        return 0;
    }
    struct termios settings;
    if (tcgetattr(port->fd, &settings) == -1) {
        perror("tcgetattr");
        return 0;
    }
    cfmakeraw(&settings);
    settings.c_cflag &= ~(CSIZE | PARENB | CSTOPB | CRTSCTS);
    settings.c_cflag |= CS8 | CREAD | CLOCAL;
    settings.c_iflag &= ~(IXON | IXOFF | IXANY);
    settings.c_cc[VMIN] = 0;
    settings.c_cc[VTIME] = 0;
    if (cfsetispeed(&settings, B115200) == -1 || cfsetospeed(&settings, B115200) == -1 ||
        tcsetattr(port->fd, TCSANOW, &settings) == -1) {
        perror("Setting serial parameters");
        return 0;
    }
    return 1;
}

static int64_t monotonic_ns(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
        perror("clock_gettime");
        return -1;
    }
    return (int64_t)now.tv_sec * NS_PER_SECOND + now.tv_nsec;
}

static int wait_for_frame_gap(int64_t next_write)
{
    const int64_t now = monotonic_ns();
    if (now < 0)
        return 0;
    const int64_t remaining = next_write - now;
    if (remaining <= 0)
        return 1;
    struct timespec delay = {remaining / NS_PER_SECOND, remaining % NS_PER_SECOND};
    while (nanosleep(&delay, &delay) == -1) {
        if (errno != EINTR) {
            perror("nanosleep");
            return 0;
        }
    }
    return 1;
}

static int remaining_ms(int64_t deadline)
{
    const int64_t now = monotonic_ns();
    if (now < 0)
        return 0;
    const int64_t remaining = deadline - now;
    if (remaining <= 0) {
        fputs("Serial request timed out.\n", stderr);
        return 0;
    }
    return (int)((remaining + NS_PER_MS - 1) / NS_PER_MS);
}

static int wait_ready(int fd, short events, int64_t deadline)
{
    for (;;) {
        const int wait_ms = remaining_ms(deadline);
        if (wait_ms == 0)
            return 0;
        struct pollfd pfd = {fd, events, 0};
        if (poll(&pfd, 1, wait_ms) == -1) {
            if (errno == EINTR)
                continue;
            perror("poll");
            return 0;
        }
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
            fputs("Serial port disconnected or unavailable.\n", stderr);
            return 0;
        }
        if (pfd.revents & events)
            return 1;
    }
}

static int write_all(int fd, const uint8_t *frame, size_t size, int64_t deadline)
{
    for (size_t sent = 0; sent < size;) {
        if (remaining_ms(deadline) == 0)
            return 0;
        const ssize_t written = write(fd, frame + sent, size - sent);
        if (written == -1) {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                if (!wait_ready(fd, POLLOUT, deadline))
                    return 0;
                continue;
            }
            perror("write");
            return 0;
        }
        if (written == 0) {
            fputs("Serial write made no progress.\n", stderr);
            return 0;
        }
        sent += (size_t)written;
    }
    return 1;
}

static int request(SerialPort *port, const uint8_t *frame, size_t size,
                   uint32_t timeout_ms, int expect_config, YdiResponseParser *parser)
{
    if (!wait_for_frame_gap(port->next_write))
        return 0;
    if (tcflush(port->fd, TCIFLUSH) == -1) {
        perror("tcflush");
        return 0;
    }

    const int64_t start = monotonic_ns();
    if (start < 0)
        return 0;
    const int64_t deadline = start + (int64_t)timeout_ms * NS_PER_MS;
    if (!write_all(port->fd, frame, size, deadline))
        return 0;

    ydi_response_init(parser, expect_config);
    while (parser->reply == YDI_PENDING) {
        if (!wait_ready(port->fd, POLLIN, deadline))
            return 0;

        uint8_t chunk[64];
        const ssize_t received = read(port->fd, chunk, sizeof chunk);
        if (received == -1) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            perror("read");
            return 0;
        }
        ydi_response_feed(parser, chunk, (size_t)received);
    }
    if (parser->reply != (expect_config ? YDI_CONFIGURATION : YDI_ACKNOWLEDGED)) {
        fputs(parser->reply == YDI_REJECTED ? "Module rejected the request.\n" :
                                             "Module returned an invalid configuration.\n", stderr);
        return 0;
    }
    const int64_t now = monotonic_ns();
    if (now < 0)
        return 0;
    port->next_write = now + YDI_FRAME_GAP_MS * NS_PER_MS;
    return 1;
}

static size_t encode_text(char *text, uint8_t *gbk)
{
    iconv_t converter = iconv_open("GBK", "UTF-8");
    if (converter == (iconv_t)-1) {
        perror("iconv_open");
        return 0;
    }
    size_t input_left = strlen(text), output_left = YDI_MAX_TEXT_BYTES;
    char *output = (char *)gbk;
    const size_t converted = iconv(converter, &text, &input_left, &output, &output_left);
    iconv_close(converter);
    if (converted != 0 || input_left != 0)
        return 0;

    const size_t size = YDI_MAX_TEXT_BYTES - output_left;
    for (size_t i = 0; i < size; ++i) {
        if (gbk[i] == ' ' || (gbk[i] >= '\t' && gbk[i] <= '\r'))
            continue;
        if (gbk[i] == 0xa1 && i + 1 < size && gbk[i + 1] == 0xa1) {
            ++i; /* GBK for U+3000, ideographic space. */
            continue;
        }
        return size;
    }
    return 0;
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
    const uint32_t timeout = ydi_speech_timeout_ms((int32_t)text_size, config.speed);
    printf("Sending GBK speech (%" PRIu32 " ms timeout)...\n", timeout);
    if (!request(port, frame, size, timeout, 0, &parser))
        return 0;
    puts("Speech acknowledged.");
    return 1;
}

int main(int argc, char **argv)
{
    const int help = argc == 2 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0);
    if (help || argc < 2 || argc > 3) {
        fprintf(help ? stdout : stderr, "Usage: %s <port> [text]\n", argv[0]);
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

    SerialPort port = {-1, 0};
    printf("Opening %s at 115200 / 8N1...\n", argv[1]);
    const int success = open_port(&port, argv[1]) && run_demo(&port, text, text_size);
    if (port.fd != -1)
        close(port.fd);
    return success ? 0 : 1;
}
