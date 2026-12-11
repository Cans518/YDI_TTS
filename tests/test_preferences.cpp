#include "support/test.hpp"

#include "core/preferences.hpp"

#include <chrono>
#include <fstream>
#include <iterator>
#include <thread>

using namespace ydi;

namespace {

struct Scratch {
    std::filesystem::path dir = std::filesystem::current_path() /
        ("preferences-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::path file = dir / u8"设置.json";

    Scratch() { CHECK(std::filesystem::create_directory(dir)); }

    ~Scratch()
    {
        std::error_code ignored;
        std::filesystem::remove_all(dir, ignored);
    }

    void write(std::string_view content) const
    {
        std::ofstream stream(file, std::ios::binary);
        stream << content;
        CHECK(stream.good());
    }

    [[nodiscard]] std::string read() const
    {
        std::ifstream stream(file, std::ios::binary);
        return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    }
};

}

TEST(preferences, utf8_round_trip_and_atomic_replace)
{
    Scratch scratch;
    CHECK(!load_preferences(scratch.file));
    UiPreferences values;
    values.theme = Theme::Dark;
    values.always_on_top = true;
    values.window_x = -120;
    values.window_y = 440;
    values.remember_preferred_port = true;
    values.preferred_port = "COM25";
    values.quick_phrases = {"中文 \"引号\" \\路径", "换行\n第二行", "😀"};
    values.record_speech("晚安");
    CHECK(save_preferences(scratch.file, values));
    CHECK(load_preferences(scratch.file) == values);

    values.theme = Theme::System;
    values.window_y.reset();
    CHECK(save_preferences(scratch.file, values));
    CHECK(load_preferences(scratch.file) == values);
    CHECK(std::distance(std::filesystem::directory_iterator(scratch.dir), std::filesystem::directory_iterator{}) == 1);
}

TEST(preferences, schema_ignores_legacy_sound_and_optional_port)
{
    Scratch scratch;
    scratch.write(R"({"preferred_port":"COM99","theme":"system","window_x":null,
        "quick_phrases":["\u4e2d\u6587","\uD83D\uDE00","\u0000"],
        "sound":{"voice_id":51,"pitch":4},"speed":30,"volume":10,
        "future":{"nested":[null,true,false,1.2e+19,{"a":"b"}]}})");
    const auto read = load_preferences(scratch.file);
    CHECK(read && read->theme == Theme::System && !read->window_x);
    CHECK(!read->remember_preferred_port && read->preferred_port.empty());
    CHECK(read->quick_phrases == std::vector<std::string>{"中文", "😀", std::string(1, '\0')});
    CHECK(save_preferences(scratch.file, *read));
    const auto json = scratch.read();
    for (const auto key : {"sound", "pitch", "voice_id", "speed", "volume", "preferred_port\""})
        CHECK(!json.contains("\"" + std::string(key)));
}

TEST(preferences, history_is_deduplicated_newest_first_and_capped)
{
    Scratch scratch;
    UiPreferences values;
    for (int index = 0; index < 25; ++index)
        values.record_speech("话术 " + std::to_string(index));
    CHECK(values.recent_history.size() == UiPreferences::RecentHistoryLimit);
    CHECK(values.recent_history.front() == "话术 24" && values.recent_history.back() == "话术 5");
    values.record_speech("话术 10");
    CHECK(values.recent_history.front() == "话术 10" && values.recent_history.size() == UiPreferences::RecentHistoryLimit);
    values.recent_history.push_back("extra");
    CHECK(save_preferences(scratch.file, values));
    auto capped = values.recent_history;
    capped.pop_back();
    CHECK(load_preferences(scratch.file)->recent_history == capped);

    std::string oversized = "{\"recent_history\":[";
    for (int index = 0; index < 25; ++index)
        oversized += (index == 0 ? "" : ",") + std::string("\"item\"");
    scratch.write(oversized + "]}");
    CHECK(load_preferences(scratch.file)->recent_history.size() == UiPreferences::RecentHistoryLimit);
}

TEST(preferences, malformed_json_and_failed_save_preserve_previous_file)
{
    Scratch scratch;
    for (const auto invalid : {"{", "{\"theme\":true}", "{\"window_x\":2147483648}", "{\"window_y\":1.2}",
                               "{\"quick_phrases\":[\"\\uD800\"]}", "{\"quick_phrases\":[\"\\uDC00\"]}",
                               "{\"quick_phrases\":[\"\xc0\xaf\"]}", "{} trailing", "{\"foo\":null,}",
                               "{\"window_x\":01}"}) {
        scratch.write(invalid);
        CHECK(!load_preferences(scratch.file));
    }
    UiPreferences values;
    CHECK(save_preferences(scratch.file, values));
    const auto original = scratch.read();
    values.quick_phrases = {"\xc0\xaf"};
    CHECK(!save_preferences(scratch.file, values));
    CHECK(scratch.read() == original);
    CHECK(!save_preferences(scratch.dir / "missing" / "preferences.json", {}));
    CHECK(!save_preferences(scratch.dir, {}));
    CHECK(std::distance(std::filesystem::directory_iterator(scratch.dir), std::filesystem::directory_iterator{}) == 1);
}

TEST(preferences, concurrent_saves_leave_one_complete_document)
{
    Scratch scratch;
    UiPreferences first;
    first.theme = Theme::Dark;
    first.quick_phrases = {std::string(20000, 'A')};
    UiPreferences second;
    second.theme = Theme::System;
    second.quick_phrases = {std::string(20000, 'B')};
    bool first_saved = false;
    bool second_saved = false;
    std::thread a([&] { first_saved = save_preferences(scratch.file, first); });
    std::thread b([&] { second_saved = save_preferences(scratch.file, second); });
    a.join();
    b.join();
    CHECK(first_saved && second_saved);
    const auto last = load_preferences(scratch.file);
    CHECK(last == first || last == second);
}

TEST(preferences, first_update_creates_app_directory_and_reloads_favorite)
{
    Scratch scratch;
    const auto file = scratch.dir / "Yidian" / "YDI_TTS" / "preferences.json";
    const auto missing = load_preferences(file);
    CHECK(!missing && missing.error() == PreferencesLoadError::Missing);
    UiPreferences after;
    after.quick_phrases = {"首次收藏"};
    CHECK(update_preferences(file, {}, after) == PreferencesUpdate::Saved);
    CHECK(load_preferences(file) == after);
    // A file in place of the application directory prevents the first save.
    scratch.write("blocked");
    CHECK(update_preferences(scratch.file / "preferences.json", {}, after) == PreferencesUpdate::Failed);
}

TEST(preferences, corrupt_file_survives_window_position_update)
{
    Scratch scratch;
    const std::string contents = R"({"quick_phrases":["还可恢复"])";
    scratch.write(contents);
    const auto loaded = load_preferences(scratch.file);
    CHECK(!loaded && loaded.error() == PreferencesLoadError::Corrupted);
    UiPreferences moved;
    moved.window_x = -10;
    moved.window_y = 200;
    CHECK(update_preferences(scratch.file, {}, moved) == PreferencesUpdate::Corrupted);
    CHECK(scratch.read() == contents);
}

TEST(preferences, updating_window_position_preserves_another_instances_favorite)
{
    Scratch scratch;
    CHECK(save_preferences(scratch.file, {}));
    const auto instance_a = load_preferences(scratch.file).value();
    const auto instance_b = load_preferences(scratch.file).value();
    auto favorite = instance_a;
    favorite.quick_phrases = {"A 的新收藏"};
    auto moved = instance_b;
    moved.window_x = -500;
    moved.window_y = 100;
    CHECK(update_preferences(scratch.file, instance_a, favorite) == PreferencesUpdate::Saved);
    CHECK(update_preferences(scratch.file, instance_b, moved) == PreferencesUpdate::Saved);
    moved.quick_phrases = favorite.quick_phrases;
    CHECK(load_preferences(scratch.file) == moved);
}

TEST(preferences, file_and_favorite_limits_protect_load_and_save)
{
    Scratch scratch;
    CHECK(save_preferences(scratch.file, {}));
    const auto initial = scratch.read();
    UiPreferences oversized;
    oversized.quick_phrases.resize(UiPreferences::QuickPhraseLimit + 1, "X");
    CHECK(!save_preferences(scratch.file, oversized));
    oversized.quick_phrases = {std::string(UiPreferences::QuickPhraseByteLimit + 1, 'X')};
    CHECK(!save_preferences(scratch.file, oversized));
    CHECK(scratch.read() == initial);
    scratch.write("{\"quick_phrases\":[\"" + oversized.quick_phrases.front() + "\"]}");
    CHECK(load_preferences(scratch.file).error() == PreferencesLoadError::Corrupted);
    oversized.quick_phrases.assign(14, std::string(UiPreferences::QuickPhraseByteLimit, 'X'));
    const auto oversized_phrase = scratch.read();
    CHECK(!save_preferences(scratch.file, oversized));
    CHECK(scratch.read() == oversized_phrase);
    scratch.write("{}" + std::string(256 * 1024, ' '));
    CHECK(load_preferences(scratch.file).error() == PreferencesLoadError::Corrupted);
}
