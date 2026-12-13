#include <doctest/doctest.h>

#include "core/preferences.hpp"
#include "core/tts_controller.hpp"
#include "support/fake_scheduler.hpp"

#include <chrono>
#include <fstream>
#include <future>
#include <iterator>
#include <thread>

using namespace ydi;

namespace {

struct Scratch {
    std::filesystem::path dir = std::filesystem::current_path() /
        ("preferences-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::path file = dir / u8"设置.json";

    Scratch() { REQUIRE(std::filesystem::create_directory(dir)); }

    ~Scratch()
    {
        std::error_code ignored;
        std::filesystem::remove_all(dir, ignored);
    }

    void write(std::string_view content) const
    {
        std::ofstream stream(file, std::ios::binary);
        stream << content;
        REQUIRE(stream.good());
    }

    [[nodiscard]] std::string read() const
    {
        std::ifstream stream(file, std::ios::binary);
        return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    }
};

}

TEST_CASE("utf8_round_trip_and_atomic_replace" * doctest::test_suite("preferences"))
{
    Scratch scratch;
    REQUIRE(!load_preferences(scratch.file));
    UiPreferences values;
    values.theme = Theme::Dark;
    values.always_on_top = true;
    values.window_x = -120;
    values.window_y = 440;
    values.remember_preferred_port = true;
    values.preferred_port = "COM25";
    values.quick_phrases = {"中文 \"引号\" \\路径", "换行\n第二行", "😀"};
    values.record_speech("晚安");
    REQUIRE(save_preferences(scratch.file, values));
    REQUIRE(load_preferences(scratch.file) == values);

    values.theme = Theme::System;
    values.window_y.reset();
    REQUIRE(save_preferences(scratch.file, values));
    REQUIRE(load_preferences(scratch.file) == values);
    REQUIRE(std::distance(std::filesystem::directory_iterator(scratch.dir), std::filesystem::directory_iterator{}) == 1);
}

TEST_CASE("schema_ignores_legacy_sound_and_optional_port" * doctest::test_suite("preferences"))
{
    Scratch scratch;
    scratch.write(R"({"preferred_port":"COM99","theme":"system","window_x":null,
        "quick_phrases":["\u4e2d\u6587","\uD83D\uDE00","\u0000"],
        "sound":{"voice_id":51,"pitch":4},"speed":30,"volume":10,
        "future":{"nested":[null,true,false,1.2e+19,{"a":"b"}]}})");
    const auto read = load_preferences(scratch.file);
    REQUIRE((read && read->theme == Theme::System && !read->window_x));
    REQUIRE((!read->remember_preferred_port && read->preferred_port.empty()));
    REQUIRE((read->quick_phrases == std::vector<std::string>{"中文", "😀", std::string(1, '\0')}));
    REQUIRE(save_preferences(scratch.file, *read));
    const auto json = scratch.read();
    for (const auto key : {"sound", "pitch", "voice_id", "speed", "volume", "preferred_port\""})
        REQUIRE(!json.contains("\"" + std::string(key)));
}

TEST_CASE("history_is_deduplicated_newest_first_and_capped" * doctest::test_suite("preferences"))
{
    Scratch scratch;
    UiPreferences values;
    for (int index = 0; index < 25; ++index)
        values.record_speech("话术 " + std::to_string(index));
    REQUIRE(values.recent_history.size() == UiPreferences::RecentHistoryLimit);
    REQUIRE((values.recent_history.front() == "话术 24" && values.recent_history.back() == "话术 5"));
    values.record_speech("话术 10");
    REQUIRE((values.recent_history.front() == "话术 10" && values.recent_history.size() == UiPreferences::RecentHistoryLimit));
    values.recent_history.push_back("extra");
    REQUIRE(save_preferences(scratch.file, values));
    auto capped = values.recent_history;
    capped.pop_back();
    REQUIRE(load_preferences(scratch.file)->recent_history == capped);

    std::string oversized = "{\"recent_history\":[";
    for (int index = 0; index < 25; ++index)
        oversized += (index == 0 ? "" : ",") + std::string("\"item\"");
    scratch.write(oversized + "]}");
    REQUIRE(load_preferences(scratch.file)->recent_history.size() == UiPreferences::RecentHistoryLimit);
}

TEST_CASE("malformed_json_and_failed_save_preserve_previous_file" * doctest::test_suite("preferences"))
{
    Scratch scratch;
    for (const auto invalid : {"{", "{\"theme\":true}", "{\"window_x\":2147483648}", "{\"window_y\":1.2}",
                               "{\"quick_phrases\":[\"\\uD800\"]}", "{\"quick_phrases\":[\"\\uDC00\"]}",
                               "{\"quick_phrases\":[\"\xc0\xaf\"]}", "{} trailing", "{\"foo\":null,}",
                               "{\"window_x\":01}"}) {
        scratch.write(invalid);
        REQUIRE(!load_preferences(scratch.file));
    }
    UiPreferences values;
    REQUIRE(save_preferences(scratch.file, values));
    const auto original = scratch.read();
    values.quick_phrases = {"\xc0\xaf"};
    REQUIRE(!save_preferences(scratch.file, values));
    REQUIRE(scratch.read() == original);
    REQUIRE(!save_preferences(scratch.dir / "missing" / "preferences.json", {}));
    REQUIRE(!save_preferences(scratch.dir, {}));
    REQUIRE(std::distance(std::filesystem::directory_iterator(scratch.dir), std::filesystem::directory_iterator{}) == 1);
}

TEST_CASE("concurrent_saves_leave_one_complete_document" * doctest::test_suite("preferences"))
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
    REQUIRE((first_saved && second_saved));
    const auto last = load_preferences(scratch.file);
    REQUIRE((last == first || last == second));
}

TEST_CASE("first_update_creates_app_directory_and_reloads_favorite" * doctest::test_suite("preferences"))
{
    Scratch scratch;
    const auto file = scratch.dir / "Yidian" / "YDI_TTS" / "preferences.json";
    const auto missing = load_preferences(file);
    REQUIRE((!missing && missing.error() == PreferencesLoadError::Missing));
    UiPreferences after;
    after.quick_phrases = {"首次收藏"};
    REQUIRE(update_preferences(file, {}, after) == PreferencesUpdate::Saved);
    REQUIRE(load_preferences(file) == after);
    // A file in place of the application directory prevents the first save.
    scratch.write("blocked");
    REQUIRE(update_preferences(scratch.file / "preferences.json", {}, after) == PreferencesUpdate::Failed);
}

TEST_CASE("corrupt_file_survives_window_position_update" * doctest::test_suite("preferences"))
{
    Scratch scratch;
    const std::string contents = R"({"quick_phrases":["还可恢复"])";
    scratch.write(contents);
    const auto loaded = load_preferences(scratch.file);
    REQUIRE((!loaded && loaded.error() == PreferencesLoadError::Corrupted));
    UiPreferences moved;
    moved.window_x = -10;
    moved.window_y = 200;
    REQUIRE(update_preferences(scratch.file, {}, moved) == PreferencesUpdate::Corrupted);
    REQUIRE(scratch.read() == contents);
}

TEST_CASE("updating_window_position_preserves_another_instances_favorite" * doctest::test_suite("preferences"))
{
    Scratch scratch;
    REQUIRE(save_preferences(scratch.file, {}));
    const auto instance_a = load_preferences(scratch.file).value();
    const auto instance_b = load_preferences(scratch.file).value();
    auto favorite = instance_a;
    favorite.quick_phrases = {"A 的新收藏"};
    auto moved = instance_b;
    moved.window_x = -500;
    moved.window_y = 100;
    REQUIRE(update_preferences(scratch.file, instance_a, favorite) == PreferencesUpdate::Saved);
    REQUIRE(update_preferences(scratch.file, instance_b, moved) == PreferencesUpdate::Saved);
    moved.quick_phrases = favorite.quick_phrases;
    REQUIRE(load_preferences(scratch.file) == moved);
}

TEST_CASE("favorite_removal_persists_across_copied_state_callbacks_and_restart" * doctest::test_suite("preferences"))
{
    Scratch scratch;
    REQUIRE(save_preferences(scratch.file, {}));
    test::FakeScheduler clock;
    const auto initial = load_preferences(scratch.file);
    REQUIRE(initial);
    auto baseline = std::make_shared<PreferencesBaseline>(*initial);
    {
        TtsController controller({}, clock, *initial, [baseline, path = scratch.file](UiState state) {
            if (const auto result = baseline->save_if_changed(path, state.preferences))
                REQUIRE(*result == PreferencesUpdate::Saved);
        });
        REQUIRE(controller.add_quick_phrase("收藏并删除"));
        REQUIRE(load_preferences(scratch.file) == controller.snapshot().preferences);
        auto prefs = controller.snapshot().preferences;
        prefs.quick_phrases.clear();
        controller.set_preferences(prefs);
    }
    const auto reloaded = load_preferences(scratch.file);
    REQUIRE(reloaded);
    TtsController restarted({}, clock, *reloaded);
    CHECK(restarted.snapshot().preferences.quick_phrases.empty());
}

TEST_CASE("preference_save_retries_preserve_pending_history_and_explicit_clear" * doctest::test_suite("preferences"))
{
    Scratch scratch;
    UiPreferences saved;
    saved.recent_history = {"甲", "乙", "丙"};
    REQUIRE(save_preferences(scratch.file, saved));
    PreferencesBaseline baseline(saved);
    auto lock = scratch.file;
    lock += ".lock";
    REQUIRE(std::filesystem::create_directory(lock));
    auto pending = saved;
    pending.record_speech("第一条");
    CHECK(baseline.save_if_changed(scratch.file, pending) == PreferencesUpdate::Failed);
    pending.record_speech("丙");
    pending.record_speech("第二条");
    CHECK(baseline.save_if_changed(scratch.file, pending) == PreferencesUpdate::Failed);
    CHECK(baseline.saved() == saved);
    REQUIRE(std::filesystem::remove(lock));
    auto concurrent = saved;
    concurrent.record_speech("另一实例");
    REQUIRE(save_preferences(scratch.file, concurrent));
    // An ordinary state callback can try the same preference snapshot again.
    REQUIRE(baseline.save_if_changed(scratch.file, pending) == PreferencesUpdate::Saved);
    const auto merged = load_preferences(scratch.file);
    REQUIRE(merged);
    CHECK((merged->recent_history == std::vector<std::string>{"第二条", "丙", "第一条", "另一实例", "甲", "乙"}));
    CHECK_FALSE(baseline.save_if_changed(scratch.file, pending));

    REQUIRE(std::filesystem::remove(lock));
    REQUIRE(std::filesystem::create_directory(lock));
    pending.recent_history.clear();
    CHECK(baseline.save_if_changed(scratch.file, pending) == PreferencesUpdate::Failed);
    pending.record_speech("清空后播报");
    REQUIRE(std::filesystem::remove(lock));
    REQUIRE(baseline.save_if_changed(scratch.file, pending) == PreferencesUpdate::Saved);
    CHECK(load_preferences(scratch.file) == pending);

    pending.recent_history.clear();
    REQUIRE(baseline.save_if_changed(scratch.file, pending) == PreferencesUpdate::Saved);
    CHECK(load_preferences(scratch.file) == pending);
}

TEST_CASE("preferences worker coalesces pending changes and flushes before destruction" * doctest::test_suite("preferences"))
{
    Scratch scratch;
    UiPreferences initial;
    initial.record_speech("旧历史");
    REQUIRE(save_preferences(scratch.file, initial));
    std::promise<void> reported;
    std::promise<void> resume;
    auto ready = reported.get_future();
    auto gate = resume.get_future();
    auto latest = initial;
    {
        PreferencesWriter writer(scratch.file, initial, [&] {
            reported.set_value();
            gate.wait();
        });
        latest.theme = Theme::Dark;
        writer.submit(latest);
        const auto status = ready.wait_for(std::chrono::seconds(2));
        latest.recent_history.clear();
        writer.submit(latest);
        latest.record_speech("第一条");
        writer.submit(latest);
        latest.record_speech("第二条");
        latest.quick_phrases = {"收藏"};
        writer.submit(latest);
        resume.set_value();
        REQUIRE(status == std::future_status::ready);
        REQUIRE(writer.flush() == PreferencesUpdate::Saved);
        latest.always_on_top = true;
        writer.submit(latest);
    }
    CHECK(load_preferences(scratch.file) == latest);
}

TEST_CASE("preferences worker reports a failed save and can retry the same snapshot" * doctest::test_suite("preferences"))
{
    Scratch scratch;
    auto lock = scratch.file;
    lock += ".lock";
    REQUIRE(std::filesystem::create_directory(lock));
    PreferencesWriter writer(scratch.file, {});
    UiPreferences prefs;
    prefs.quick_phrases = {"收藏"};
    writer.submit(prefs);
    CHECK(writer.flush() == PreferencesUpdate::Failed);
    REQUIRE(std::filesystem::remove(lock));
    writer.submit(prefs);
    CHECK(writer.flush() == PreferencesUpdate::Saved);
    CHECK(load_preferences(scratch.file) == prefs);
}

TEST_CASE("file_and_favorite_limits_protect_load_and_save" * doctest::test_suite("preferences"))
{
    Scratch scratch;
    REQUIRE(save_preferences(scratch.file, {}));
    const auto initial = scratch.read();
    UiPreferences oversized;
    oversized.quick_phrases.resize(UiPreferences::QuickPhraseLimit + 1, "X");
    REQUIRE(!save_preferences(scratch.file, oversized));
    oversized.quick_phrases = {std::string(UiPreferences::QuickPhraseByteLimit + 1, 'X')};
    REQUIRE(!save_preferences(scratch.file, oversized));
    REQUIRE(scratch.read() == initial);
    scratch.write("{\"quick_phrases\":[\"" + oversized.quick_phrases.front() + "\"]}");
    REQUIRE(load_preferences(scratch.file).error() == PreferencesLoadError::Corrupted);
    oversized.quick_phrases.assign(14, std::string(UiPreferences::QuickPhraseByteLimit, 'X'));
    const auto oversized_phrase = scratch.read();
    REQUIRE(!save_preferences(scratch.file, oversized));
    REQUIRE(scratch.read() == oversized_phrase);
    scratch.write("{}" + std::string(256 * 1024, ' '));
    REQUIRE(load_preferences(scratch.file).error() == PreferencesLoadError::Corrupted);
}

TEST_CASE("glaze_preserves_legacy_json_and_bluetooth_merges" * doctest::test_suite("preferences"))
{
    Scratch scratch;
    scratch.write("\xef\xbb\xbf" R"({"theme":"future","window_x":null,"quick_phrases":["\u0000\u0001"]})" " \r\n");
    const auto loaded = load_preferences(scratch.file);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->theme == Theme::Light);
    REQUIRE(!loaded->window_x);
    REQUIRE(!loaded->show_bluetooth_ports);
    REQUIRE(loaded->quick_phrases == std::vector{std::string("\0\1", 2)});

    auto enabled = *loaded;
    enabled.show_bluetooth_ports = true;
    REQUIRE(update_preferences(scratch.file, *loaded, enabled) == PreferencesUpdate::Saved);
    auto moved = *loaded;
    moved.window_y = 12;
    REQUIRE(update_preferences(scratch.file, *loaded, moved) == PreferencesUpdate::Saved);
    enabled.window_y = 12;
    REQUIRE(load_preferences(scratch.file) == enabled);
}

TEST_CASE("glaze_validates_unknown_values_and_caps_nesting" * doctest::test_suite("preferences"))
{
    Scratch scratch;
    scratch.write("{\"future\":" + std::string(63, '[') + "null" + std::string(63, ']') + "}");
    REQUIRE(load_preferences(scratch.file).has_value());
    scratch.write("{\"future\":" + std::string(65, '[') + std::string(65, ']') + "}");
    REQUIRE(load_preferences(scratch.file).error() == PreferencesLoadError::Corrupted);
    for (const auto json : {R"({"future":"\uD800"})", R"({"future":01})", R"({"preferred_port":null})",
                            R"({"show_bluetooth_ports":"true"})"})
    {
        scratch.write(json);
        REQUIRE(load_preferences(scratch.file).error() == PreferencesLoadError::Corrupted);
    }
}
