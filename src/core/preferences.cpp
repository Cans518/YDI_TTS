#include "core/preferences.hpp"

#include "core/utf8.hpp"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace ydi {
namespace {

struct InvalidJson {};

constexpr std::string_view hex_digits = "0123456789abcdef";
constexpr std::size_t PreferencesByteLimit = 256 * 1024;

bool valid_quick_phrases(const std::vector<std::string>& phrases)
{
    return phrases.size() <= UiPreferences::QuickPhraseLimit && std::ranges::all_of(phrases, [](const auto& text) {
        return text.size() <= UiPreferences::QuickPhraseByteLimit;
    });
}

void append_utf8(std::string& result, unsigned code)
{
    if (code < 0x80) {
        result += static_cast<char>(code);
        return;
    }
    if (code >= 0x10000)
        result += static_cast<char>(0xf0 | (code >> 18));
    if (code >= 0x800)
        result += static_cast<char>((code < 0x10000 ? 0xe0 : 0x80) | ((code >> 12) & 0x3f));
    result += static_cast<char>((code < 0x800 ? 0xc0 : 0x80) | ((code >> 6) & 0x3f));
    result += static_cast<char>(0x80 | (code & 0x3f));
}

class JsonReader {
public:
    explicit JsonReader(std::string_view input) : input_(input) {}

    UiPreferences read()
    {
        UiPreferences result;
        object([&](const std::string& key) {
            if (key == "theme") {
                const auto theme = string();
                if (theme == "dark")
                    result.theme = Theme::Dark;
                else if (theme == "system")
                    result.theme = Theme::System;
                else
                    result.theme = Theme::Light;
            } else if (key == "always_on_top") {
                result.always_on_top = boolean();
            } else if (key == "window_x") {
                result.window_x = coordinate();
            } else if (key == "window_y") {
                result.window_y = coordinate();
            } else if (key == "remember_preferred_port") {
                result.remember_preferred_port = boolean();
            } else if (key == "preferred_port") {
                result.preferred_port = string();
            } else if (key == "quick_phrases") {
                result.quick_phrases = strings();
                if (!valid_quick_phrases(result.quick_phrases))
                    throw InvalidJson{};
            } else if (key == "recent_history") {
                result.recent_history = strings(UiPreferences::RecentHistoryLimit);
            } else {
                skip_value(0);
            }
        });
        spaces();
        if (!input_.empty())
            throw InvalidJson{};
        if (!result.remember_preferred_port)
            result.preferred_port.clear();
        return result;
    }

private:
    void spaces()
    {
        while (!input_.empty() && std::string_view(" \t\r\n").contains(input_.front()))
            input_.remove_prefix(1);
    }

    char peek()
    {
        spaces();
        return input_.empty() ? '\0' : input_.front();
    }

    bool eat(char token)
    {
        if (peek() != token)
            return false;
        input_.remove_prefix(1);
        return true;
    }

    void require(char token)
    {
        if (!eat(token))
            throw InvalidJson{};
    }

    void literal(std::string_view token)
    {
        spaces();
        if (!input_.starts_with(token))
            throw InvalidJson{};
        input_.remove_prefix(token.size());
    }

    template<class ReadMember>
    void object(ReadMember member)
    {
        require('{');
        if (eat('}'))
            return;
        do {
            const auto key = string();
            require(':');
            member(key);
        } while (eat(','));
        require('}');
    }

    template<class ReadElement>
    void array(ReadElement element)
    {
        require('[');
        if (eat(']'))
            return;
        do {
            element();
        } while (eat(','));
        require(']');
    }

    unsigned hex_quad()
    {
        if (input_.size() < 4)
            throw InvalidJson{};
        unsigned value = 0;
        for (char digit : input_.substr(0, 4)) {
            if (digit >= 'A' && digit <= 'F')
                digit = static_cast<char>(digit - 'A' + 'a');
            const auto position = hex_digits.find(digit);
            if (position == std::string_view::npos)
                throw InvalidJson{};
            value = (value << 4) | static_cast<unsigned>(position);
        }
        input_.remove_prefix(4);
        return value;
    }

    void escape(std::string& result)
    {
        if (input_.empty())
            throw InvalidJson{};
        const char token = input_.front();
        input_.remove_prefix(1);
        switch (token) {
        case '"': case '\\': case '/': result += token; break;
        case 'b': result += '\b'; break;
        case 'f': result += '\f'; break;
        case 'n': result += '\n'; break;
        case 'r': result += '\r'; break;
        case 't': result += '\t'; break;
        case 'u': {
            auto code = hex_quad();
            if (code >= 0xd800 && code <= 0xdbff) {
                if (!input_.starts_with("\\u"))
                    throw InvalidJson{};
                input_.remove_prefix(2);
                const auto low = hex_quad();
                if (low < 0xdc00 || low > 0xdfff)
                    throw InvalidJson{};
                code = 0x10000 + ((code - 0xd800) << 10) + low - 0xdc00;
            } else if (code >= 0xdc00 && code <= 0xdfff) {
                throw InvalidJson{};
            }
            append_utf8(result, code);
            break;
        }
        default: throw InvalidJson{};
        }
    }

    std::string string()
    {
        require('"');
        std::string result;
        while (!input_.empty()) {
            const auto byte = input_.front();
            input_.remove_prefix(1);
            if (byte == '"')
                return result;
            if (static_cast<unsigned char>(byte) < 0x20)
                throw InvalidJson{};
            if (byte == '\\')
                escape(result);
            else
                result += byte;
        }
        throw InvalidJson{};
    }

    bool boolean()
    {
        if (peek() == 't') {
            literal("true");
            return true;
        }
        literal("false");
        return false;
    }

    std::vector<std::string> strings(std::size_t limit = std::string_view::npos)
    {
        std::vector<std::string> result;
        array([&] {
            auto value = string();
            if (result.size() < limit)
                result.push_back(std::move(value));
        });
        return result;
    }

    void digits()
    {
        const auto end = input_.find_first_not_of("0123456789");
        if (end == 0)
            throw InvalidJson{};
        input_.remove_prefix(std::min(end, input_.size()));
    }

    std::string_view number()
    {
        spaces();
        const auto before = input_;
        if (input_.starts_with('-'))
            input_.remove_prefix(1);
        if (input_.starts_with('0'))
            input_.remove_prefix(1);
        else
            digits();
        if (input_.starts_with('.')) {
            input_.remove_prefix(1);
            digits();
        }
        if (input_.starts_with('e') || input_.starts_with('E')) {
            input_.remove_prefix(1);
            if (input_.starts_with('+') || input_.starts_with('-'))
                input_.remove_prefix(1);
            digits();
        }
        return before.substr(0, before.size() - input_.size());
    }

    std::optional<int> coordinate()
    {
        if (peek() == 'n') {
            literal("null");
            return std::nullopt;
        }
        const auto token = number();
        int value = 0;
        const auto [end, error] = std::from_chars(token.data(), token.data() + token.size(), value);
        if (error != std::errc{} || end != token.data() + token.size())
            throw InvalidJson{};
        return value;
    }

    void skip_value(int depth)
    {
        if (depth == 64)
            throw InvalidJson{};
        switch (peek()) {
        case '{': object([&](const std::string&) { skip_value(depth + 1); }); break;
        case '[': array([&] { skip_value(depth + 1); }); break;
        case '"': string(); break;
        case 't': case 'f': boolean(); break;
        case 'n': literal("null"); break;
        default: number(); break;
        }
    }

    std::string_view input_;
};

void write_string(std::ostream& output, std::string_view value)
{
    if (!detail::valid_utf8(value))
        throw InvalidJson{};
    output << '"';
    for (const unsigned char byte : value) {
        if (byte == '"' || byte == '\\')
            output << '\\' << static_cast<char>(byte);
        else if (byte < 0x20)
            output << "\\u00" << hex_digits[byte >> 4] << hex_digits[byte & 0xf];
        else
            output << static_cast<char>(byte);
    }
    output << '"';
}

void write_array(std::ostream& output, const std::vector<std::string>& values, std::size_t count)
{
    output << '[';
    for (std::size_t index = 0; index < count; ++index) {
        if (index != 0)
            output << ", ";
        write_string(output, values[index]);
    }
    output << ']';
}

std::string_view theme_name(Theme theme)
{
    switch (theme) {
    case Theme::Light: return "light";
    case Theme::Dark: return "dark";
    case Theme::System: return "system";
    }
    return "light";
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
    return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    std::error_code error;
    std::filesystem::rename(from, to, error);
    return !error;
#endif
}

class PreferencesLock {
public:
    explicit PreferencesLock(std::filesystem::path path)
    {
        path += ".lock";
        // Bound the UI wait if another instance stalls while saving.
        for (int attempt = 0; attempt < 25; ++attempt) {
#ifdef _WIN32
            file_ = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file_ != INVALID_HANDLE_VALUE || GetLastError() != ERROR_SHARING_VIOLATION)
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
        if (!*this)
            return;
#ifdef _WIN32
        CloseHandle(file_);
#else
        close(file_);
#endif
    }

    explicit operator bool() const
    {
#ifdef _WIN32
        return file_ != INVALID_HANDLE_VALUE;
#else
        return file_ >= 0;
#endif
    }

private:
#ifdef _WIN32
    HANDLE file_ = INVALID_HANDLE_VALUE;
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
    if (recent_history.size() > RecentHistoryLimit)
        recent_history.resize(RecentHistoryLimit);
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
    if (!input.eof() || input.bad() || contents.size() > PreferencesByteLimit || !detail::valid_utf8(contents))
        return std::unexpected(PreferencesLoadError::Corrupted);
    std::string_view json(contents);
    if (json.starts_with("\xef\xbb\xbf"))
        json.remove_prefix(3);
    try {
        return JsonReader(json).read();
    } catch (const InvalidJson&) {
        return std::unexpected(PreferencesLoadError::Corrupted);
    }
}

bool save_preferences(const std::filesystem::path& path, const UiPreferences& values)
{
    if (path.filename().empty() || !valid_quick_phrases(values.quick_phrases))
        return false;

    // Reserve a unique sibling directory so concurrent saves use distinct files on the same volume.
    static std::atomic_uint64_t sequence{0};
    const auto time = std::chrono::steady_clock::now().time_since_epoch().count();
    TemporaryFile temp;
    while (temp.directory.empty()) {
        auto candidate = path.parent_path() / (".ydi-preferences-" + std::to_string(time)
                                              + "-" + std::to_string(sequence.fetch_add(1)));
        std::error_code error;
        if (std::filesystem::create_directory(candidate, error))
            temp.directory = std::move(candidate);
        else if (error && error != std::errc::file_exists)
            return false;
    }
    temp.file = temp.directory / "preferences.json";

    std::ofstream output(temp.file, std::ios::binary);
    if (!output)
        return false;
    try {
        output << "{\n  \"theme\": ";
        write_string(output, theme_name(values.theme));
        output << ",\n  \"always_on_top\": " << (values.always_on_top ? "true" : "false");
        if (values.window_x)
            output << ",\n  \"window_x\": " << std::to_string(*values.window_x);
        if (values.window_y)
            output << ",\n  \"window_y\": " << std::to_string(*values.window_y);
        output << ",\n  \"remember_preferred_port\": " << (values.remember_preferred_port ? "true" : "false");
        if (values.remember_preferred_port) {
            output << ",\n  \"preferred_port\": ";
            write_string(output, values.preferred_port);
        }
        output << ",\n  \"quick_phrases\": ";
        write_array(output, values.quick_phrases, values.quick_phrases.size());
        output << ",\n  \"recent_history\": ";
        write_array(output, values.recent_history, std::min(values.recent_history.size(), UiPreferences::RecentHistoryLimit));
        output << "\n}\n";
    } catch (const InvalidJson&) {
        return false;
    }
    output.close();
    std::error_code error;
    return output && std::filesystem::file_size(temp.file, error) <= PreferencesByteLimit && !error
        && replace_file(temp.file, path);
}

PreferencesUpdate update_preferences(const std::filesystem::path& path, const UiPreferences& before,
                                     const UiPreferences& after)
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
    if (after.recent_history != before.recent_history) {
        if (after.recent_history.empty())
            merged.recent_history.clear();
        else
            merged.record_speech(after.recent_history.front());
    }
    if (current == merged || save_preferences(path, merged))
        return PreferencesUpdate::Saved;
    return PreferencesUpdate::Failed;
}

}
