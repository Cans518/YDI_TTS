#include "platform/posix_serial_port.hpp"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <termios.h>
#include <thread>
#include <unistd.h>

namespace ydi::posix {
namespace {

constexpr std::size_t ReceiveLimit = 64 * 1024;
constexpr short DisconnectEvents = POLLERR | POLLHUP | POLLNVAL;

bool would_block(int code) { return code == EAGAIN || code == EWOULDBLOCK; }

int poll_retry(pollfd* fds, nfds_t count, int timeout)
{
    int result;
    do {
        result = ::poll(fds, count, timeout);
    } while (result < 0 && errno == EINTR);
    return result;
}

struct Descriptor {
    int fd = -1;
    ~Descriptor() { if (fd >= 0) ::close(fd); }
};

}

std::optional<std::vector<PortInfo>> enumerate_serial_ports(bool bluetooth, const std::filesystem::path& directory)
{
    std::vector<PortInfo> ports;
    std::error_code ec;
    const std::filesystem::directory_iterator end;
    for (std::filesystem::directory_iterator entry(directory, ec); !ec && entry != end; entry.increment(ec)) {
        const auto name = entry->path().filename().string();
#ifdef __APPLE__
        if (!name.starts_with("cu.") || (!bluetooth && name.contains("Bluetooth")))
            continue;
#else
        if (!name.starts_with("ttyUSB") && !name.starts_with("ttyACM") && !name.starts_with("ttyS")
            && !name.starts_with("ttyAMA") && !(bluetooth && name.starts_with("rfcomm")))
            continue;
#endif
        PortInfo port{entry->path().string(), name};
        if (!port.valid())
            continue;
        std::error_code status_error;
        if (entry->is_character_file(status_error))
            ports.push_back(std::move(port));
        else if (status_error && status_error != std::errc::no_such_file_or_directory)
            return std::nullopt;
    }
    if (ec)
        return std::nullopt;
    return ports;
}

struct SerialPort::Connection {
    struct WriteRequest {
        WriteId id;
        Bytes bytes;
        std::size_t offset = 0;
    };

    Descriptor serial;
    Descriptor wake_read;
    Descriptor wake_write;
    std::mutex mutex;
    bool stopping = false;
    std::string error;
    std::deque<WriteRequest> writes;
    WriteId last_write = 0;
    std::deque<ReceiveBatch> received;
    std::size_t received_bytes = 0;
    std::thread worker;

    void wake() const noexcept
    {
        ssize_t result;
        do {
            result = ::write(wake_write.fd, "w", 1);
        } while (result < 0 && errno == EINTR);
        // A full pipe already has a wakeup pending.
    }

    void drain_wake() const noexcept
    {
        char buffer[256];
        ssize_t result;
        do {
            result = ::read(wake_read.fd, buffer, sizeof buffer);
        } while (result > 0 || (result < 0 && errno == EINTR));
    }

    void collect()
    {
        char buffer[4096];
        for (;;) {
            // Read ahead of each write so pending bytes keep the previous frame's ID.
            pollfd fd{serial.fd, POLLIN, 0};
            if (poll_retry(&fd, 1, 0) < 0) {
                error = std::strerror(errno);
                return;
            }
            if (!(fd.revents & POLLIN)) {
                if (fd.revents & DisconnectEvents)
                    error = "串口已断开";
                return;
            }
            const auto n = ::read(serial.fd, buffer, sizeof buffer);
            if (n < 0) {
                if (errno == EINTR)
                    continue;
                if (!would_block(errno) || (fd.revents & DisconnectEvents))
                    error = std::strerror(errno);
                return;
            }
            if (n == 0) {
                error = "串口已断开";
                return;
            }
            const auto size = static_cast<std::size_t>(n);
            if (size > ReceiveLimit - received_bytes) {
                error = "串口接收缓冲区溢出（64 KiB），请重新连接。";
                return;
            }
            if (received.empty() || received.back().after_write != last_write)
                received.push_back({last_write, {}});
            received.back().bytes.append(buffer, size);
            received_bytes += size;
        }
    }

    void write_next()
    {
        auto& request = writes.front();
        const auto n = ::write(serial.fd, request.bytes.data() + request.offset, request.bytes.size() - request.offset);
        if (n < 0) {
            if (errno != EINTR && !would_block(errno))
                error = std::strerror(errno);
            return;
        }
        if (n == 0) {
            error = "串口已断开";
            return;
        }
        request.offset += static_cast<std::size_t>(n);
        if (request.offset == request.bytes.size()) {
            last_write = request.id;
            writes.pop_front();
        }
    }

    void run(SerialPort& owner, std::uint64_t generation)
    {
        const std::weak_ptr lifetime = owner.generation_;
        pollfd fds[]{{serial.fd, POLLIN, 0}, {wake_read.fd, POLLIN, 0}};
        for (;;) {
            const int status = poll_retry(fds, 2, -1);
            const int poll_error = errno;
            if (fds[1].revents & POLLIN)
                drain_wake();
            bool readable;
            bool failed;
            {
                const std::scoped_lock lock(mutex);
                if (stopping)
                    return;
                const bool was_empty = received.empty();
                if (status < 0)
                    error = std::strerror(poll_error);
                else if (fds[0].revents || !writes.empty())
                    collect();
                if (error.empty() && (fds[0].revents & POLLOUT) && !writes.empty())
                    write_next();
                failed = !error.empty();
                if (failed) {
                    received.clear();
                    received_bytes = 0;
                }
                readable = was_empty && !received.empty();
                fds[0].events = POLLIN | (writes.empty() ? 0 : POLLOUT);
            }
            if (readable || failed) {
                owner.dispatch_([&owner, lifetime, generation, failed, handler = owner.event_handler()] {
                    const auto current = lifetime.lock();
                    if (!current || *current != generation)
                        return;
                    if (failed) {
                        owner.error_ = owner.error_message();
                        owner.stop();
                    } else {
                        const std::scoped_lock lock(owner.connection_->mutex);
                        if (owner.connection_->received.empty())
                            return;
                    }
                    if (handler)
                        handler(failed ? Event::Error : Event::Readable);
                });
            }
            if (failed)
                return;
        }
    }
};

SerialPort::SerialPort(UiDispatcher dispatch) : dispatch_(std::move(dispatch)) {}
SerialPort::~SerialPort() { stop(); }

bool SerialPort::open(std::string_view port, const SerialSettings& settings)
{
    stop();
    if (settings != SerialSettings{})
        return false;
    Descriptor serial{::open(std::string(port).c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW)};
    termios config{};
    if (serial.fd >= 0 && flock(serial.fd, LOCK_EX | LOCK_NB) == 0 && tcgetattr(serial.fd, &config) == 0) {
        cfmakeraw(&config);
        config.c_cflag = CS8 | CLOCAL | CREAD;
        config.c_iflag = 0;
        config.c_cc[VMIN] = 1;
        config.c_cc[VTIME] = 0;
        if (cfsetspeed(&config, B115200) == 0 && tcsetattr(serial.fd, TCSAFLUSH, &config) == 0)
            return adopt(std::exchange(serial.fd, -1));
    }
    error_ = std::strerror(errno);
    return false;
}

bool SerialPort::adopt(int fd)
{
    Descriptor serial{fd};
    auto connection = std::make_unique<Connection>();
    connection->serial.fd = std::exchange(serial.fd, -1);
    int pipe_fds[2];
    if (::pipe(pipe_fds) < 0) {
        error_ = std::strerror(errno);
        return false;
    }
    connection->wake_read.fd = pipe_fds[0];
    connection->wake_write.fd = pipe_fds[1];
    for (const int pipe_fd : pipe_fds) {
        if (fcntl(pipe_fd, F_SETFL, O_NONBLOCK) < 0 || fcntl(pipe_fd, F_SETFD, FD_CLOEXEC) < 0) {
            error_ = std::strerror(errno);
            return false;
        }
    }
    try {
        connection->worker = std::thread([this, state = connection.get(), generation = *generation_] {
            state->run(*this, generation);
        });
    } catch (const std::system_error& failure) {
        error_ = failure.what();
        return false;
    }
    error_.clear();
    connection_ = std::move(connection);
    return true;
}

void SerialPort::stop() noexcept
{
    ++*generation_;
    if (auto connection = std::move(connection_)) {
        {
            const std::scoped_lock lock(connection->mutex);
            connection->stopping = true;
        }
        connection->wake();
        connection->worker.join();
    }
}

void SerialPort::close() noexcept
{
    stop();
}

bool SerialPort::is_open() const noexcept
{
    if (!connection_)
        return false;
    const std::scoped_lock lock(connection_->mutex);
    return connection_->error.empty();
}

std::string SerialPort::error_message() const
{
    if (connection_) {
        const std::scoped_lock lock(connection_->mutex);
        if (!connection_->error.empty())
            return connection_->error;
    }
    return error_;
}

std::ptrdiff_t SerialPort::write(ByteView bytes, WriteId id)
{
    if (!connection_ || bytes.size() > PTRDIFF_MAX)
        return -1;
    if (!bytes.empty()) {
        {
            const std::scoped_lock lock(connection_->mutex);
            if (!connection_->error.empty())
                return -1;
            connection_->writes.push_back({id, Bytes(bytes)});
        }
        connection_->wake();
    }
    return static_cast<std::ptrdiff_t>(bytes.size());
}

std::deque<ISerialTransport::ReceiveBatch> SerialPort::read_available()
{
    if (!connection_)
        return {};
    const std::scoped_lock lock(connection_->mutex);
    connection_->received_bytes = 0;
    return std::exchange(connection_->received, {});
}

}
