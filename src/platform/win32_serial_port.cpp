#include "platform/win32_serial_port.hpp"

#include <asio/io_context.hpp>
#include <asio/post.hpp>
#include <asio/serial_port.hpp>
#include <asio/strand.hpp>
#include <asio/write.hpp>
#include <wil/resource.h>

#include "platform/win32_detail.hpp"

#include <array>
#include <atomic>
#include <future>
#include <mutex>
#include <thread>

namespace ydi::win32 {
namespace {

constexpr std::size_t ReceiveLimit = 64 * 1024;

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
    // Wait for input without polling. The strand cancels an idle read when a write arrives.
    COMMTIMEOUTS timeouts{1, 0, 0, 0, 750};
    if (!SetCommState(handle, &dcb) || !SetCommTimeouts(handle, &timeouts)
        || !PurgeComm(handle, PURGE_RXCLEAR | PURGE_TXCLEAR))
        return GetLastError();
    return ERROR_SUCCESS;
}

DWORD purge_rx(HANDLE handle)
{
    return PurgeComm(handle, PURGE_RXCLEAR) ? ERROR_SUCCESS : GetLastError();
}

}

struct SerialPort::Connection {
    struct WriteRequest {
        WriteId id;
        Bytes bytes;
    };

    Connection(SerialPort& owner, PurgeRx purge)
        : owner(owner), life(owner.generation_), generation(*owner.generation_), purge(purge) {}

    SerialPort& owner;
    const std::weak_ptr<std::uint64_t> life;
    const std::uint64_t generation;
    const PurgeRx purge;
    asio::io_context context;
    asio::strand<asio::io_context::executor_type> strand{context.get_executor()};
    asio::executor_work_guard<asio::io_context::executor_type> work{context.get_executor()};
    asio::serial_port port{strand};
    std::thread worker;

    // Port state belongs to the strand. The UI only shares the receive queue and the failure flag.
    std::deque<WriteRequest> writes;
    std::array<char, 4096> buffer;
    WriteId last_write = 0;
    bool reading = false;
    bool writing = false;
    bool canceling_read = false;
    bool stopping = false;

    std::mutex mutex;
    std::deque<ReceiveBatch> received;
    std::size_t received_bytes = 0;
    bool readable_pending = false;
    std::atomic<bool> failed = false;

    void stop() noexcept
    {
        try {
            asio::post(strand, [this] {
                stopping = true;
                if (port.is_open())
                    CancelIoEx(port.native_handle(), nullptr);
                asio::error_code error;
                port.close(error);
                work.reset();
            });
        } catch (...) {
            context.stop();
        }
        worker.join();
    }

    void enqueue(WriteRequest request)
    {
        if (failed || stopping)
            return;
        writes.push_back(std::move(request));
        if (!reading) {
            if (!writing)
                start_write();
        } else if (!canceling_read) {
            canceling_read = true;
            asio::error_code error;
            port.cancel(error);
            if (error)
                report_error(static_cast<DWORD>(error.value()));
        }
    }

    void start_read()
    {
        reading = true;
        port.async_read_some(asio::buffer(buffer), [this](const asio::error_code& error, std::size_t size) {
            reading = false;
            const auto canceled = std::exchange(canceling_read, false);
            if (stopping || failed)
                return;
            // A completed read may win the cancellation race. Preserve its original write ID.
            if (size != 0 && !receive(size)) {
                report_error(ERROR_BUFFER_OVERFLOW);
                return;
            }
            if (error && !(canceled && error == asio::error::operation_aborted)) {
                report_error(static_cast<DWORD>(error.value()));
                return;
            }
            if (writes.empty())
                start_read();
            else
                start_write();
        });
    }

    void start_write()
    {
        // The pending read has retired. Clear driver RX immediately before submitting this frame.
        if (const auto code = purge(port.native_handle()); code != ERROR_SUCCESS) {
            report_error(code);
            return;
        }
        writing = true;
        const auto& request = writes.front();
        const auto frame_size = request.bytes.size();
        asio::async_write(port, asio::buffer(request.bytes),
            [frame_size](const asio::error_code& error, std::size_t transferred) {
                // Submit one whole frame. The Win32 write timeout can produce a short write.
                return error || transferred != 0 ? std::size_t{0} : frame_size;
            },
            [this, frame_size](const asio::error_code& error, std::size_t size) {
                writing = false;
                if (stopping || failed)
                    return;
                if (error || size != frame_size) {
                    report_error(error ? static_cast<DWORD>(error.value()) : ERROR_WRITE_FAULT);
                    return;
                }
                last_write = writes.front().id;
                writes.pop_front();
                if (writes.empty())
                    start_read();
                else
                    start_write();
            });
    }

    bool receive(std::size_t size)
    {
        bool post = false;
        {
            const std::scoped_lock lock(mutex);
            if (size > ReceiveLimit - received_bytes) {
                received.clear();
                received_bytes = 0;
                return false;
            }
            if (received.empty() || received.back().after_write != last_write)
                received.push_back({last_write, {}});
            received.back().bytes.append(buffer.data(), size);
            received_bytes += size;
            post = !std::exchange(readable_pending, true);
        }
        if (post) {
            owner.dispatch_([owner = &owner, life = life, generation = generation] {
                const auto current = life.lock();
                if (!current || *current != generation)
                    return;
                {
                    const std::scoped_lock lock(owner->connection_->mutex);
                    owner->connection_->readable_pending = false;
                }
                if (const auto handler = owner->event_handler())
                    handler(Event::Readable);
            });
        }
        return true;
    }

    void report_error(DWORD code)
    {
        failed = true;
        owner.dispatch_([owner = &owner, life = life, generation = generation, code] {
            const auto current = life.lock();
            if (!current || *current != generation)
                return;
            owner->fail(code);
            owner->stop();
            owner->post_event(Event::Error, *owner->generation_);
        });
    }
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
    wil::unique_hfile file(CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                        FILE_FLAG_OVERLAPPED, nullptr));
    if (!file) {
        fail(GetLastError());
        return false;
    }
    if (const auto code = configure(file.get(), settings); code != ERROR_SUCCESS) {
        fail(code);
        return false;
    }
    return adopt(file.release(), purge_rx);
}

bool SerialPort::adopt(void* handle, PurgeRx purge)
{
    wil::unique_hfile file(handle);
    stop();
    auto connection = std::make_unique<Connection>(*this, purge);
    try {
        std::packaged_task<asio::error_code()> start([&] {
            asio::error_code error;
            connection->port.assign(file.get(), error);
            if (!error)
                file.release();
            return error;
        });
        auto opened = start.get_future();
        asio::post(connection->strand, std::move(start));
        connection->worker = std::thread([current = connection.get()] { current->context.run(); });
        if (const auto error = opened.get()) {
            fail(static_cast<DWORD>(error.value()));
            connection->stop();
            return false;
        }
        asio::post(connection->strand, [current = connection.get()] { current->start_read(); });
    } catch (const std::exception& exception) {
        if (connection->worker.joinable())
            connection->stop();
        error_ = exception.what();
        return false;
    }
    connection_ = std::move(connection);
    return true;
}

void SerialPort::stop() noexcept
{
    ++*generation_;
    if (auto connection = std::move(connection_))
        connection->stop();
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
    return connection_ != nullptr;
}

std::ptrdiff_t SerialPort::write(ByteView bytes, WriteId id)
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
        asio::post(connection_->strand, [current = connection_.get(), request = Connection::WriteRequest{id, Bytes(bytes)}]() mutable {
            current->enqueue(std::move(request));
        });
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
    if (code == ERROR_BUFFER_OVERFLOW) {
        error_ = "串口接收缓冲区溢出（64 KiB），请重新连接。";
        return;
    }
    wchar_t message[512]{};
    const auto count = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                      nullptr, code, 0, message, 512, nullptr);
    const std::wstring_view text(message, count);
    const auto end = text.find_last_not_of(L" \r\n");
    error_ = end == std::wstring_view::npos ? std::string{} : detail::utf8(text.substr(0, end + 1));
    if (error_.empty())
        error_ = "Win32 错误 " + std::to_string(code);
}

}
