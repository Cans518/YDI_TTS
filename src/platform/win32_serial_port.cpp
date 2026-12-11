#include "platform/win32_serial_port.hpp"

#include "platform/win32_detail.hpp"

#include <atomic>
#include <deque>
#include <mutex>
#include <thread>

namespace ydi::win32 {
namespace {

DWORD configure(HANDLE handle, const SerialSettings& settings)
{
    DCB dcb{};
    dcb.DCBlength = sizeof(dcb);
    dcb.BaudRate = static_cast<DWORD>(settings.baud_rate);
    dcb.ByteSize = static_cast<BYTE>(settings.data_bits);
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.XonChar = 0x11;
    dcb.XoffChar = 0x13;
    // Wake periodically to service queued writes when the device is silent.
    COMMTIMEOUTS timeouts{MAXDWORD, MAXDWORD, 25, 0, 750};
    if (!SetCommState(handle, &dcb) || !SetCommTimeouts(handle, &timeouts)
        || !PurgeComm(handle, PURGE_RXCLEAR | PURGE_TXCLEAR))
        return GetLastError();
    return ERROR_SUCCESS;
}

DWORD complete(HANDLE handle, HANDLE stop, OVERLAPPED& io, DWORD& size, BOOL done)
{
    if (done)
        return ERROR_SUCCESS;
    if (const auto code = GetLastError(); code != ERROR_IO_PENDING)
        return code;

    const HANDLE events[]{stop, io.hEvent};
    if (WaitForMultipleObjects(2, events, FALSE, INFINITE) == WAIT_OBJECT_0 + 1)
        return GetOverlappedResult(handle, &io, &size, FALSE) ? ERROR_SUCCESS : GetLastError();

    // Also covers a close racing with submission after the UI's CancelIoEx.
    CancelIoEx(handle, &io);
    GetOverlappedResult(handle, &io, &size, TRUE);
    return ERROR_OPERATION_ABORTED;
}

}

struct SerialPort::Connection {
    detail::UniqueHandle handle;
    detail::UniqueHandle stop{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    detail::UniqueHandle io{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    std::uint64_t generation = 0;
    std::thread worker;
    std::mutex mutex;
    std::deque<Bytes> writes;
    Bytes received;
    bool readable_pending = false;
    std::atomic<bool> failed = false;
};

SerialPort::SerialPort(UiDispatcher dispatch) : dispatch_(std::move(dispatch)) {}

SerialPort::~SerialPort()
{
    stop();
}

bool SerialPort::open(std::string_view port, const SerialSettings& settings)
{
    stop();
    error_.clear();
    const auto name = detail::widen(port);
    if (!detail::is_com_name(name) || settings != SerialSettings{}) {
        fail(ERROR_INVALID_PARAMETER);
        return false;
    }

    const auto path = L"\\\\.\\" + name;
    const auto handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_OVERLAPPED, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        fail(GetLastError());
        return false;
    }

    detail::UniqueHandle file(handle);
    auto connection = std::make_unique<Connection>();
    connection->handle = std::move(file);
    if (!connection->stop || !connection->io) {
        fail(ERROR_NOT_ENOUGH_MEMORY);
        return false;
    }
    if (const auto status = configure(handle, settings); status != ERROR_SUCCESS) {
        fail(status);
        return false;
    }

    connection->generation = *generation_;
    try {
        connection->worker = std::thread([this, current = connection.get()] { run(*current); });
    } catch (const std::system_error& exception) {
        error_ = exception.what();
        return false;
    }
    connection_ = std::move(connection);
    return true;
}

void SerialPort::stop() noexcept
{
    ++*generation_;
    if (auto connection = std::move(connection_)) {
        SetEvent(connection->stop.get());
        CancelIoEx(connection->handle.get(), nullptr);
        connection->worker.join();
    }
}

void SerialPort::close() noexcept
{
    const bool had_connection = connection_ != nullptr;
    stop();
    if (had_connection) {
        try {
            post_event(Event::Closed, *generation_);
        } catch (...) {
            // The connection is already closed even if posting runs out of memory.
        }
    }
}

bool SerialPort::is_open() const noexcept
{
    // The UI retires the handle when it handles the posted error.
    return connection_ != nullptr;
}

std::ptrdiff_t SerialPort::write(ByteView bytes)
{
    if (!connection_ || connection_->failed) {
        if (error_.empty())
            fail(ERROR_DEVICE_NOT_CONNECTED);
        return -1;
    }
    if (bytes.size() > MAXDWORD || bytes.size() > PTRDIFF_MAX) {
        fail(ERROR_INVALID_PARAMETER);
        return -1;
    }
    if (!bytes.empty()) {
        const std::scoped_lock lock(connection_->mutex);
        connection_->writes.emplace_back(bytes);
    }
    return static_cast<std::ptrdiff_t>(bytes.size());
}

Bytes SerialPort::read_available()
{
    if (!connection_)
        return {};
    const std::scoped_lock lock(connection_->mutex);
    return std::exchange(connection_->received, {});
}

void SerialPort::post_event(Event event, std::uint64_t generation)
{
    dispatch_([life = std::weak_ptr(generation_), generation, handler = event_handler(), event] {
        const auto current = life.lock();
        if (current && *current == generation && handler)
            handler(event);
    });
}

void SerialPort::fail(DWORD code)
{
    wchar_t message[512]{};
    const auto count = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                      nullptr, code, 0, message, 512, nullptr);
    const std::wstring_view text(message, count);
    const auto end = text.find_last_not_of(L" \r\n");
    error_ = end == std::wstring_view::npos ? std::string{} : detail::utf8(text.substr(0, end + 1));
    if (error_.empty())
        error_ = "Win32 错误 " + std::to_string(code);
}

void SerialPort::run(Connection& connection)
{
    const auto handle = connection.handle.get();
    const auto stop = connection.stop.get();
    // Read the connection's immutable generation, assigned before launching the worker.
    const auto generation = connection.generation;
    const auto life = std::weak_ptr(generation_);
    char buffer[4096];
    DWORD code = ERROR_SUCCESS;

    while (WaitForSingleObject(stop, 0) == WAIT_TIMEOUT) {
        Bytes outgoing;
        {
            const std::scoped_lock lock(connection.mutex);
            if (!connection.writes.empty()) {
                outgoing = std::move(connection.writes.front());
                connection.writes.pop_front();
            }
        }

        OVERLAPPED io{};
        io.hEvent = connection.io.get();
        ResetEvent(io.hEvent);
        DWORD size = 0;
        const auto writing = !outgoing.empty();
        const auto done = writing ? WriteFile(handle, outgoing.data(), static_cast<DWORD>(outgoing.size()), &size, &io)
                                  : ReadFile(handle, buffer, sizeof(buffer), &size, &io);
        code = complete(handle, stop, io, size, done);
        if (code != ERROR_SUCCESS)
            break;
        if (writing) {
            if (size != outgoing.size()) {
                code = ERROR_WRITE_FAULT;
                break;
            }
        } else if (size) {
            bool post = false;
            {
                const std::scoped_lock lock(connection.mutex);
                connection.received.append(buffer, size);
                post = !std::exchange(connection.readable_pending, true);
            }
            if (post) {
                dispatch_([this, life, generation] {
                    const auto current = life.lock();
                    if (!current || *current != generation)
                        return;
                    {
                        const std::scoped_lock lock(connection_->mutex);
                        connection_->readable_pending = false;
                    }
                    // Capture the transaction handler on its event loop before posting.
                    post_event(Event::Readable, generation);
                });
            }
        }
    }

    if (code != ERROR_SUCCESS && WaitForSingleObject(stop, 0) == WAIT_TIMEOUT) {
        connection.failed = true;
        dispatch_([this, life, generation, code] {
            const auto current = life.lock();
            if (!current || *current != generation)
                return;
            fail(code);
            this->stop();
            post_event(Event::Error, *generation_);
        });
    }
}

}
