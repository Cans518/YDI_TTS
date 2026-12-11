#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ydi {

enum class Theme { Light, Dark, System };

struct UiPreferences {
    static constexpr std::size_t RecentHistoryLimit = 20;

    Theme theme = Theme::Light;
    bool always_on_top = false;
    std::optional<int> window_x;
    std::optional<int> window_y;
    bool remember_preferred_port = false;
    std::string preferred_port;
    std::vector<std::string> quick_phrases;
    std::vector<std::string> recent_history;

    void record_speech(std::string text);
    bool operator==(const UiPreferences&) const = default;
};

// Missing, unreadable and malformed preferences all leave defaults to the caller.
[[nodiscard]] std::optional<UiPreferences> load_preferences(const std::filesystem::path& path);
[[nodiscard]] bool save_preferences(const std::filesystem::path& path, const UiPreferences& values);

}
