#include "core/preferences.hpp"

#include <glaze/json/read.hpp>
#include <glaze/json/write.hpp>
#include <utf8.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <mutex>
#include <ranges>
#include <string_view>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <wil/resource.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace ydi {

template<class PreferredPort>
struct PreferencesDocument {
    std::string theme = "light";
    bool always_on_top = false;
    std::optional<int> window_x;
    std::optional<int> window_y;
    bool remember_preferred_port = false;
    PreferredPort preferred_port;
    bool show_bluetooth_ports = false;
    std::vector<std::string> quick_phrases;
    std::vector<std::string> recent_history;
};

namespace {

constexpr std::size_t PreferencesByteLimit = 256 * 1024;
constexpr std::uint32_t PreferencesDepthLimit = 65; // Top-level object plus 64 nested containers.

bool valid_quick_phrases(const std::vector<std::string>& phrases)
{
    return phrases.size() <= UiPreferences::QuickPhraseLimit && std::ranges::all_of(phrases, [](const auto& text) {
        return text.size() <= UiPreferences::QuickPhraseByteLimit;
    });
}

Theme read_theme(std::string_view theme)
{
    if (theme == "dark")
        return Theme::Dark;
    if (theme == "system")
        return Theme::System;
    return Theme::Light;
}

std::string theme_name(Theme theme)
{
    if (theme == Theme::Dark)
        return "dark";
    if (theme == Theme::System)
        return "system";
    return "light";
}

void cap_history(std::vector<std::string>& history)
{
    if (history.size() > UiPreferences::RecentHistoryLimit)
        history.resize(UiPreferences::RecentHistoryLimit);
}

struct TemporaryFile {
    std::filesystem::path directory;
    std::filesystem::path file;

    ~TemporaryFile()
    {
        std::error_code ignored;
        if (!file.empty())
            std::filesystem::remove(file, ignored);
        if (!directory.empty())
            std::filesystem::remove(directory, ignored);
    }
};

bool replace_file(const std::filesystem::path& from, const std::filesystem::path& to)
{
#ifdef _WIN32
    // Concurrent replacements and readers can briefly hold the destination open.
    for (int attempt = 0; attempt < 25; ++attempt) {
        if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return true;
        const auto error = GetLastError();
        if (error != ERROR_SHARING_VIOLATION && error != ERROR_ACCESS_DENIED
            && error != ERROR_ALREADY_EXISTS && error != ERROR_FILE_EXISTS)
            return false;
        const auto attributes = GetFileAttributesW(to.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY))
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
#else
    std::error_code error;
    std::filesystem::rename(from, to, error);
    return !error;
#endif
}

#ifndef _WIN32
bool sync_file(const std::filesystem::path& path, int flags)
{
    const int fd = ::open(path.c_str(), flags | O_CLOEXEC);
    if (fd < 0)
        return false;
    int result;
    do {
        result = ::fsync(fd);
    } while (result < 0 && errno == EINTR);
    const int closed = ::close(fd);
    return result == 0 && closed == 0;
}
#endif

class PreferencesLock {
public:
    explicit PreferencesLock(std::filesystem::path path)
    {
        path += ".lock";
        // Bound the UI wait if another instance stalls while saving.
        for (int attempt = 0; attempt < 25; ++attempt) {
#ifdef _WIN32
            const auto handle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                                            FILE_ATTRIBUTE_NORMAL, nullptr);
            if (handle != INVALID_HANDLE_VALUE) {
                file_.reset(handle);
                break;
            }
            if (GetLastError() != ERROR_SHARING_VIOLATION)
                break;
#else
            file_ = open(path.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
            if (file_ < 0 || flock(file_, LOCK_EX | LOCK_NB) == 0)
                break;
            close(file_);
            file_ = -1;
#endif
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    PreferencesLock(const PreferencesLock&) = delete;
    PreferencesLock& operator=(const PreferencesLock&) = delete;
    ~PreferencesLock()
    {
#ifndef _WIN32
        if (*this)
            close(file_);
#endif
    }

    explicit operator bool() const
    {
#ifdef _WIN32
        return static_cast<bool>(file_);
#else
        return file_ >= 0;
#endif
    }

private:
#ifdef _WIN32
    wil::unique_hfile file_;
#else
    int file_ = -1;
#endif
};

}

void UiPreferences::record_speech(std::string text)
{
    if (text.empty())
        return;
    std::erase(recent_history, text);
    recent_history.insert(recent_history.begin(), std::move(text));
    cap_history(recent_history);
}

std::expected<UiPreferences, PreferencesLoadError> load_preferences(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::error_code error;
        const auto status = std::filesystem::symlink_status(path, error);
        return std::unexpected(status.type() == std::filesystem::file_type::not_found
            ? PreferencesLoadError::Missing : PreferencesLoadError::Corrupted);
    }
    std::string contents(PreferencesByteLimit + 1, '\0');
    input.read(contents.data(), static_cast<std::streamsize>(contents.size()));
    contents.resize(static_cast<std::size_t>(input.gcount()));
    if (!input.eof() || input.bad() || contents.size() > PreferencesByteLimit || contents.contains('\0')
        || !utf8::is_valid(contents))
        return std::unexpected(PreferencesLoadError::Corrupted);
    std::string_view json(contents);
    if (json.starts_with("\xef\xbb\xbf"))
        json.remove_prefix(3);
    PreferencesDocument<std::string> document;
    constexpr auto options = glz::opts_validate{glz::opts{.error_on_unknown_keys = false}};
    glz::context context{};
    context.depth = static_cast<std::uint32_t>(glz::max_recursive_depth_limit) - PreferencesDepthLimit;
    if (glz::read<options>(document, json, context)
        || !valid_quick_phrases(document.quick_phrases))
        return std::unexpected(PreferencesLoadError::Corrupted);
    cap_history(document.recent_history);
    return UiPreferences{
        .theme = read_theme(document.theme),
        .always_on_top = document.always_on_top,
        .window_x = document.window_x,
        .window_y = document.window_y,
        .remember_preferred_port = document.remember_preferred_port,
        .preferred_port = document.remember_preferred_port ? std::move(document.preferred_port) : "",
        .show_bluetooth_ports = document.show_bluetooth_ports,
        .quick_phrases = std::move(document.quick_phrases),
        .recent_history = std::move(document.recent_history)
    };
}

bool save_preferences(const std::filesystem::path& path, const UiPreferences& values)
{
    if (path.filename().empty() || !valid_quick_phrases(values.quick_phrases))
        return false;

    PreferencesDocument<std::optional<std::string>> document{
        .theme = theme_name(values.theme),
        .always_on_top = values.always_on_top,
        .window_x = values.window_x,
        .window_y = values.window_y,
        .remember_preferred_port = values.remember_preferred_port,
        .preferred_port = values.remember_preferred_port ? std::optional(values.preferred_port) : std::nullopt,
        .show_bluetooth_ports = values.show_bluetooth_ports,
        .quick_phrases = values.quick_phrases,
        .recent_history = values.recent_history
    };
    cap_history(document.recent_history);
    const auto valid = [](const std::string& value) { return utf8::is_valid(value); };
    if ((document.preferred_port && !valid(*document.preferred_port))
        || !std::ranges::all_of(document.quick_phrases, valid)
        || !std::ranges::all_of(document.recent_history, valid))
        return false;

    struct WriteOptions : glz::opts {
        bool escape_control_characters = true;
    };
    const auto json = glz::write<WriteOptions{}>(document);
    if (!json || json->size() > PreferencesByteLimit)
        return false;

    // Reserve a unique sibling directory so concurrent saves use distinct files on the same volume.
    static std::atomic_uint64_t sequence{0};
    const auto time = std::chrono::steady_clock::now().time_since_epoch().count();
    TemporaryFile temp;
    for (int attempt = 0; attempt < 1024 && temp.directory.empty(); ++attempt) {
        auto candidate = path.parent_path() / (".ydi-preferences-" + std::to_string(time)
                                              + "-" + std::to_string(sequence.fetch_add(1)));
        std::error_code error;
        if (std::filesystem::create_directory(candidate, error))
            temp.directory = std::move(candidate);
        else if (error && error != std::errc::file_exists)
            return false;
    }
    if (temp.directory.empty())
        return false;
    temp.file = temp.directory / "preferences.json";

    std::ofstream output(temp.file, std::ios::binary);
    if (!output)
        return false;
    output.write(json->data(), static_cast<std::streamsize>(json->size()));
    output.close();
    if (!output)
        return false;
#ifndef _WIN32
    if (!sync_file(temp.file, O_RDWR))
        return false;
#endif
    if (!replace_file(temp.file, path))
        return false;
#ifndef _WIN32
    sync_file(path.has_parent_path() ? path.parent_path() : ".", O_RDONLY | O_DIRECTORY);
#endif
    return true;
}

PreferencesUpdate update_preferences(const std::filesystem::path& path, const UiPreferences& before,
                                     const UiPreferences& after, bool clear_history)
{
    if (path.filename().empty())
        return PreferencesUpdate::Failed;
    std::error_code error;
    if (!path.parent_path().empty())
        std::filesystem::create_directories(path.parent_path(), error);
    if (error)
        return PreferencesUpdate::Failed;

    const PreferencesLock lock(path);
    if (!lock)
        return PreferencesUpdate::Failed;
    auto current = load_preferences(path);
    if (!current && current.error() == PreferencesLoadError::Corrupted)
        return PreferencesUpdate::Corrupted;
    auto merged = current.value_or(UiPreferences{});

    const auto merge_field = [&]<class T>(T UiPreferences::*field) {
        if (before.*field != after.*field)
            merged.*field = after.*field;
    };
    merge_field(&UiPreferences::theme);
    merge_field(&UiPreferences::always_on_top);
    if (before.window_x != after.window_x || before.window_y != after.window_y) {
        merged.window_x = after.window_x;
        merged.window_y = after.window_y;
    }
    merge_field(&UiPreferences::remember_preferred_port);
    merge_field(&UiPreferences::preferred_port);
    merge_field(&UiPreferences::show_bluetooth_ports);
    if (!merged.remember_preferred_port)
        merged.preferred_port.clear();

    if (before.quick_phrases != after.quick_phrases) {
        for (const auto& text : before.quick_phrases) {
            if (!std::ranges::contains(after.quick_phrases, text))
                std::erase(merged.quick_phrases, text);
        }
        for (const auto& text : after.quick_phrases) {
            if (!std::ranges::contains(before.quick_phrases, text) && !std::ranges::contains(merged.quick_phrases, text))
                merged.quick_phrases.push_back(text);
        }
    }
    const auto& history = after.recent_history;
    if (clear_history || (history.empty() && history != before.recent_history)) {
        merged.recent_history.clear();
        for (const auto& text : history | std::views::reverse)
            merged.record_speech(text);
    } else if (history != before.recent_history) {
        // A speech moves to the front. The unchanged suffix keeps its previous relative order.
        auto changed = history.rbegin();
        auto previous = before.recent_history.rbegin();
        for (; changed != history.rend(); ++changed) {
            previous = std::find(previous, before.recent_history.rend(), *changed);
            if (previous == before.recent_history.rend())
                break;
            ++previous;
        }
        for (; changed != history.rend(); ++changed)
            merged.record_speech(*changed);
    }
    if (current == merged || save_preferences(path, merged))
        return PreferencesUpdate::Saved;
    return PreferencesUpdate::Failed;
}

std::optional<PreferencesUpdate> PreferencesBaseline::save_if_changed(const std::filesystem::path& path,
                                                                      const UiPreferences& values,
                                                                      bool clear_history)
{
    if (clear_history || (values.recent_history.empty() && !saved_.recent_history.empty()))
        clear_history_pending_ = true;
    if (values == saved_ && !clear_history_pending_)
        return std::nullopt;

    const auto result = update_preferences(path, saved_, values, clear_history_pending_);
    if (result == PreferencesUpdate::Saved) {
        saved_ = values;
        clear_history_pending_ = false;
    }
    return result;
}

struct PreferencesWriter::Worker {
    Worker(std::filesystem::path path, UiPreferences initial, std::function<void()> changed)
        : path(std::move(path)), baseline(initial), latest(std::move(initial)), changed(std::move(changed)),
          thread([this] { run(); }) {}

    ~Worker()
    {
        {
            const std::lock_guard lock(mutex);
            stopping = true;
        }
        wake.notify_all();
        thread.join();
    }

    struct Request {
        UiPreferences values;
        bool clear_history;
    };

    void run()
    {
        std::unique_lock lock(mutex);
        for (;;) {
            wake.wait(lock, [this] { return stopping || pending.has_value(); });
            if (stopping)
                return;
            auto request = std::move(*pending);
            pending.reset();
            writing = true;
            lock.unlock();
            auto result = PreferencesUpdate::Failed;
            try {
                result = baseline.save_if_changed(path, request.values, request.clear_history)
                    .value_or(PreferencesUpdate::Saved);
            } catch (const std::exception&) {
                // A failed allocation or filesystem operation leaves the saved baseline unchanged.
            }
            lock.lock();
            const bool report = !pending && status != result;
            if (!pending)
                status = result;
            lock.unlock();
            if (report && changed) {
                try {
                    changed();
                } catch (const std::exception&) {
                    // Retain the result for flush() if posting to the host fails.
                }
            }
            lock.lock();
            writing = false;
            wake.notify_all();
        }
    }

    const std::filesystem::path path;
    PreferencesBaseline baseline;
    mutable std::mutex mutex;
    std::condition_variable wake;
    UiPreferences latest;
    std::optional<Request> pending;
    std::optional<PreferencesUpdate> status;
    bool writing = false;
    bool stopping = false;
    const std::function<void()> changed;
    std::thread thread;
};

PreferencesWriter::PreferencesWriter(std::filesystem::path path, UiPreferences initial, std::function<void()> changed)
    : worker_(std::make_unique<Worker>(std::move(path), std::move(initial), std::move(changed))) {}

PreferencesWriter::~PreferencesWriter()
{
    flush();
}

void PreferencesWriter::submit(const UiPreferences& values)
{
    auto& worker = *worker_;
    const std::lock_guard lock(worker.mutex);
    if (values == worker.latest && (worker.pending || worker.writing
        || !worker.status || worker.status == PreferencesUpdate::Saved))
        return;

    const bool clear_history = (worker.pending && worker.pending->clear_history)
        || (!worker.latest.recent_history.empty() && values.recent_history.empty());
    worker.latest = values;
    worker.pending = Worker::Request{values, clear_history};
    worker.wake.notify_all();
}

std::optional<PreferencesUpdate> PreferencesWriter::status() const
{
    const std::lock_guard lock(worker_->mutex);
    return worker_->status;
}

std::optional<PreferencesUpdate> PreferencesWriter::flush()
{
    std::unique_lock lock(worker_->mutex);
    worker_->wake.wait(lock, [this] { return !worker_->writing && !worker_->pending; });
    return worker_->status;
}

}
