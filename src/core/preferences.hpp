#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ydi {

enum class Theme { Light, Dark, System };

struct UiPreferences {
    static constexpr std::size_t RecentHistoryLimit = 20;
    static constexpr std::size_t QuickPhraseLimit = 128;
    static constexpr std::size_t QuickPhraseByteLimit = 20 * 1024;

    Theme theme = Theme::Light;
    bool always_on_top = false;
    std::optional<int> window_x;
    std::optional<int> window_y;
    bool remember_preferred_port = false;
    std::string preferred_port;
    bool show_bluetooth_ports = false;
    std::vector<std::string> quick_phrases;
    std::vector<std::string> recent_history;

    void record_speech(std::string text);
    bool operator==(const UiPreferences&) const = default;
};

enum class PreferencesLoadError { Missing, Corrupted };
enum class PreferencesUpdate { Saved, Corrupted, Failed };

[[nodiscard]] std::expected<UiPreferences, PreferencesLoadError> load_preferences(const std::filesystem::path& path);
// Atomic whole-file replacement for callers that own the document.
[[nodiscard]] bool save_preferences(const std::filesystem::path& path, const UiPreferences& values);
// Instances merge their local changes into the current document while holding a file lock.
[[nodiscard]] PreferencesUpdate update_preferences(const std::filesystem::path& path,
                                                   const UiPreferences& before, const UiPreferences& after);

}
