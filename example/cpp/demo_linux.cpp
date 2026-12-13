#include "ydi_tts_protocol.hpp"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <iconv.h>
#include <iostream>
#include <poll.h>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <termios.h>
#include <time.h>
#include <unistd.h>

namespace {

constexpr std::int64_t ns_per_ms = 1000000;
constexpr std::int64_t ns_per_second = 1000000000;

[[noreturn]] void system_error(const char* operation)
{
    throw std::system_error(errno, std::generic_category(), operation);
}

std::int64_t monotonic_ns()
{
    timespec now{};
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1)
        system_error("clock_gettime");
    return static_cast<std::int64_t>(now.tv_sec) * ns_per_second + now.tv_nsec;
}

int remaining_ms(std::int64_t deadline)
{
    const auto remaining = deadline - monotonic_ns();
    if (remaining <= 0)
        throw std::runtime_error("Serial request timed out.");
    return static_cast<int>((remaining + ns_per_ms - 1) / ns_per_ms);
}

class SerialPort {
public:
    explicit SerialPort(const char* name) : fd_(open(name, O_RDWR | O_NOCTTY | O_NONBLOCK))
    {
        if (fd_ == -1)
            system_error("open");
        try {
            configure();
        } catch (...) {
            close(fd_);
            throw;
        }
    }

    ~SerialPort() { close(fd_); }
    SerialPort(const SerialPort&) = delete;
    SerialPort& operator=(const SerialPort&) = delete;

    ydi::ResponseParser request(const ydi::Bytes& frame, ydi::ExpectedReply expected,
                                std::int32_t timeout_ms)
    {
        const auto gap = next_write_ - monotonic_ns();
        if (gap > 0) {
            timespec delay{static_cast<time_t>(gap / ns_per_second), static_cast<long>(gap % ns_per_second)};
            while (nanosleep(&delay, &delay) == -1) {
                if (errno != EINTR)
                    system_error("nanosleep");
            }
        }
        if (tcflush(fd_, TCIFLUSH) == -1)
            system_error("tcflush");

        const auto deadline = monotonic_ns() + timeout_ms * ns_per_ms;
        write_all(frame, deadline);

        ydi::ResponseParser parser(expected);
        ydi::Bytes chunk(64);
        while (parser.reply() == ydi::Reply::Pending) {
            wait_ready(POLLIN, deadline);
            chunk.resize(64);
            const auto received = read(fd_, chunk.data(), chunk.size());
            if (received == -1) {
                if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                    continue;
                system_error("read");
            }
            chunk.resize(static_cast<std::size_t>(received));
            parser.feed(chunk);
        }
        if (parser.reply() == ydi::Reply::Rejected)
            throw std::runtime_error("Module rejected the request.");
        if (parser.reply() == ydi::Reply::InvalidConfiguration)
            throw std::runtime_error("Module returned an invalid configuration.");
        next_write_ = monotonic_ns() + ydi::frame_gap_ms * ns_per_ms;
        return parser;
    }

private:
    void wait_ready(short events, std::int64_t deadline)
    {
        for (;;) {
            pollfd pfd{fd_, events, 0};
            if (poll(&pfd, 1, remaining_ms(deadline)) == -1) {
                if (errno == EINTR)
                    continue;
                system_error("poll");
            }
            if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))
                throw std::runtime_error("Serial port disconnected or unavailable.");
            if (pfd.revents & events)
                return;
        }
    }

    void write_all(const ydi::Bytes& frame, std::int64_t deadline)
    {
        for (std::size_t sent = 0; sent < frame.size();) {
            remaining_ms(deadline);
            const auto written = write(fd_, frame.data() + sent, frame.size() - sent);
            if (written == -1) {
                if (errno == EINTR)
                    continue;
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    wait_ready(POLLOUT, deadline);
                    continue;
                }
                system_error("write");
            }
            if (written == 0)
                throw std::runtime_error("Serial write made no progress.");
            sent += static_cast<std::size_t>(written);
        }
    }

    void configure()
    {
        termios settings{};
        if (tcgetattr(fd_, &settings) == -1)
            system_error("tcgetattr");
        cfmakeraw(&settings);
        settings.c_cflag &= ~(CSIZE | PARENB | CSTOPB | CRTSCTS);
        settings.c_cflag |= CS8 | CREAD | CLOCAL;
        settings.c_iflag &= ~(IXON | IXOFF | IXANY);
        settings.c_cc[VMIN] = 0;
        settings.c_cc[VTIME] = 0;
        if (cfsetispeed(&settings, B115200) == -1 || cfsetospeed(&settings, B115200) == -1 ||
            tcsetattr(fd_, TCSANOW, &settings) == -1)
            system_error("Setting serial parameters");
    }

    int fd_;
    std::int64_t next_write_ = 0;
};

ydi::Bytes encode_text(char* text)
{
    ydi::Bytes gbk(ydi::max_text_bytes);
    const auto converter = iconv_open("GBK", "UTF-8");
    if (converter == (iconv_t)-1)
        system_error("iconv_open");
    auto input_left = std::strlen(text);
    auto output_left = gbk.size();
    auto* output = reinterpret_cast<char*>(gbk.data());
    const auto converted = iconv(converter, &text, &input_left, &output, &output_left);
    iconv_close(converter);
    if (converted != 0 || input_left != 0)
        return {};

    gbk.resize(gbk.size() - output_left);
    for (std::size_t i = 0; i < gbk.size(); ++i) {
        if (gbk[i] == ' ' || (gbk[i] >= '\t' && gbk[i] <= '\r'))
            continue;
        if (gbk[i] == 0xa1 && i + 1 < gbk.size() && gbk[i + 1] == 0xa1) {
            ++i; // GBK for U+3000, ideographic space.
            continue;
        }
        return gbk;
    }
    return {};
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
    port.request(ydi::text_frame(text), ExpectedReply::Acknowledgement, timeout);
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
