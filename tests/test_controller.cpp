#include "support/fake_scheduler.hpp"
#include "support/memory_transport.hpp"
#include "support/device_reply.hpp"

#include <doctest/doctest.h>

#include "core/tts_controller.hpp"

using namespace ydi;

TEST_CASE("frame log IDs survive eviction and clear" * doctest::test_suite("controller"))
{
    FrameLog log(2);
    log.record(1, FrameDirection::Tx, ByteView("\x00\xff", 2));
    log.record(2, FrameDirection::Rx, "\x4f");
    REQUIRE(log.entries().size() == 2);
    const auto retained = log.entries().back().id;
    CHECK(log.entries().front().hex() == "00 FF");
    CHECK(log.copy_text() == "1 ms TX 00 FF\n2 ms RX 4F\n");
    CHECK(retained > log.entries().front().id);
    log.record(3, FrameDirection::Tx, "A");
    CHECK(log.entries().front().id == retained);
    const auto latest = log.entries().back().id;
    log.clear();
    log.record(4, FrameDirection::Rx, "B");
    CHECK(log.entries().front().id > latest);
}

namespace {

struct Workflow {
    test::FakeScheduler clock;
    std::shared_ptr<test::MemoryTransport> port = std::make_shared<test::MemoryTransport>();
    std::vector<UiState> snapshots;
    TtsController controller;

    explicit Workflow(UiPreferences preferences = {})
        : controller(port, clock, std::move(preferences), [this](UiState snapshot) {
              snapshots.push_back(std::move(snapshot));
          })
    {
        controller.update_ports({{"COM3", "USB"}, {"COM11", "UART"}});
        controller.set_text("中文ABC");
    }

    void open()
    {
        REQUIRE(controller.select_port("COM3"));
        REQUIRE(controller.open_port());
    }

    void ack()
    {
        port->feed("\x4f");
        clock.advance(FrameGapMs);
    }

    void ack_steps(int count)
    {
        for (int index = 0; index < count; ++index)
            ack();
    }

    void read(ByteView reply)
    {
        REQUIRE(controller.read_configuration());
        port->feed(reply);
        clock.advance(FrameGapMs);
    }
};

}

TEST_CASE("open_writes_zero_and_connection_test_writes_three" * doctest::test_suite("controller"))
{
    Workflow w;
    auto& c = w.controller;
    REQUIRE(!c.snapshot().can_send());
    REQUIRE((!c.apply_sound() && !c.read_configuration()));
    REQUIRE(w.port->writes.empty());
    const auto count = w.snapshots.size();
    c.update_ports({{"COM11", "UART"}, {"COM3", "USB"}});
    REQUIRE(w.snapshots.size() == count);
    c.update_ports({{"COM3", "USB new"}, {"COM11", "UART"}});
    REQUIRE(w.snapshots.size() == count + 1);
    w.open();
    REQUIRE(w.port->settings == SerialSettings{115200, 8, 1, SerialSettings::Parity::None,
                                           SerialSettings::FlowControl::None});
    REQUIRE(w.port->writes.empty());
    REQUIRE((c.snapshot().connected() && c.snapshot().can_send() && !c.snapshot().can_open()));
    REQUIRE(!c.select_port("COM11"));
    REQUIRE(c.snapshot().focus_text_request == 1);
    REQUIRE(c.snapshot().connection_detail().contains("串口已打开"));
    REQUIRE(!c.snapshot().last_module_response_ms);
    REQUIRE(c.test_connection());
    REQUIRE((!c.snapshot().can_operate() && !c.send_speech()));
    w.clock.advance(12);
    w.port->feed("\x4f");
    REQUIRE(c.snapshot().last_module_response_ms == 12);
    REQUIRE(c.snapshot().connection_detail() == "最近模块响应时间");
    w.clock.advance(FrameGapMs);
    w.ack_steps(2);
    REQUIRE((w.port->writes == std::vector<Bytes>{status_query_frame(), text_frame("[t9]"), text_frame("[m56]")}));
    REQUIRE((c.snapshot().can_send() && c.snapshot().tone == NoticeTone::Success));
    REQUIRE(c.frame_log().copy_text().contains("0 ms TX FD 00 01 21"));
    c.clear_frame_log();
    REQUIRE(c.frame_log().entries().empty());
    c.close_port();
    REQUIRE((!c.snapshot().last_module_response_ms && c.snapshot().can_open()));
}

TEST_CASE("speech_wait_monotonic_and_editor_independent" * doctest::test_suite("controller"))
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    REQUIRE(c.send_speech());
    REQUIRE(c.snapshot().send_label() == "准备中");
    w.ack_steps(2);
    REQUIRE(c.snapshot().send_label() == "等待中");
    REQUIRE(c.snapshot().speech_wait->budget_ms == 10000);
    REQUIRE((w.port->writes == std::vector<Bytes>{text_frame("[t9]"), text_frame("[m56]"),
                                             text_frame("\xd6\xd0\xce\xc4" "ABC")}));
    w.clock.advance(999);
    REQUIRE(c.snapshot().speech_wait->elapsed_ms == 0);
    w.clock.advance(1);
    REQUIRE(c.snapshot().speech_wait->elapsed_ms == 1000);
    REQUIRE(c.snapshot().notice.contains("已等待 1 秒"));
    c.set_text("下一段文本");
    REQUIRE(w.port->writes.back() == text_frame("\xd6\xd0\xce\xc4" "ABC"));
    REQUIRE((!c.send_speech() && !c.read_configuration()));
    w.ack();
    REQUIRE(c.snapshot().text == "下一段文本");
    REQUIRE((c.snapshot().can_send() && c.snapshot().send_label() == "发送"));
    REQUIRE(!c.snapshot().speech_wait);
    REQUIRE((c.snapshot().preferences.recent_history == std::vector<std::string>{"中文ABC"}));
    const auto completed = c.snapshot().notice;
    w.clock.advance(1100);
    REQUIRE(c.snapshot().notice == completed);
}

TEST_CASE("long_speech_acceptance_rejection_and_close" * doctest::test_suite("controller"))
{
    for (const auto [bytes, outcome] : {std::pair{40, 0}, {500, 0}, {40, 1}, {40, 2}}) {
        Workflow w;
        w.open();
        auto& c = w.controller;
        std::string chinese;
        for (int index = 0; index < bytes / 2; ++index)
            chinese += "中";
        c.set_text(chinese);
        REQUIRE(c.send_speech());
        w.ack_steps(2);
        w.clock.advance(1200);
        REQUIRE((c.snapshot().busy() && w.port->is_open()));
        REQUIRE(w.port->writes.size() == 3);
        REQUIRE(w.port->writes.back().size() == static_cast<std::size_t>(bytes + 5));
        REQUIRE(!c.send_speech());
        if (outcome == 2)
            c.close_port();
        else
            w.port->feed(outcome == 0 ? "\x4f" : "\x45");
        w.clock.advance(FrameGapMs);
        REQUIRE((!c.snapshot().busy() && !c.snapshot().speech_wait));
        REQUIRE(w.port->is_open() == (outcome == 0));
        REQUIRE(c.snapshot().can_send() == (outcome == 0));
        REQUIRE(c.snapshot().preferences.recent_history.size() == (outcome == 0 ? 1U : 0U));
    }
}

TEST_CASE("text_validation_and_recovery_after_success" * doctest::test_suite("controller"))
{
    Workflow w;
    auto& c = w.controller;
    c.set_text("🙂");
    REQUIRE((!c.send_speech() && c.snapshot().validation_notice));
    REQUIRE((c.snapshot().focus_text_request == 1 && w.port->writes.empty()));
    w.open();
    REQUIRE(!c.send_speech());
    REQUIRE(c.snapshot().focus_text_request == 3);
    REQUIRE((c.snapshot().validation_notice && c.snapshot().notice.contains("不支持")));
    c.set_text("有效文本");
    REQUIRE((c.snapshot().can_send() && c.snapshot().notice.contains("已就绪")));
    c.set_text("🙂");
    c.set_text("");
    REQUIRE((!c.snapshot().can_send() && c.snapshot().notice.contains("请输入")));
    std::string long_text;
    for (int index = 0; index < 251; ++index)
        long_text += "中";
    c.set_text(long_text);
    REQUIRE((c.snapshot().byte_count_label() == "502/500 字节" && !c.snapshot().can_send()));
    c.set_text("恢复发送");
    REQUIRE(c.send_speech());
    c.set_text("🙂");
    REQUIRE(c.snapshot().tone == NoticeTone::Busy);
    w.ack_steps(3);
    REQUIRE((c.snapshot().validation_notice && c.snapshot().notice.contains("不支持")));
    REQUIRE(!c.snapshot().can_send());
    c.set_text("继续播报");
    REQUIRE((c.snapshot().can_send() && !c.snapshot().validation_notice));
}

TEST_CASE("applied_levels_use_submitted_values_and_preserve_pending_edits" * doctest::test_suite("controller"))
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    REQUIRE(c.snapshot().confirmed == Configuration{});
    c.set_volume_level(3);
    REQUIRE(c.apply_volume());
    REQUIRE((c.snapshot().submitted->volume == 8 && c.snapshot().confirmed.volume == 2));
    c.set_volume_level(1);
    w.ack_steps(4);
    REQUIRE((w.port->writes == std::vector<Bytes>{status_query_frame(), text_frame("[t9]"),
                                             text_frame("[m56]"), text_frame("[v8]")}));
    REQUIRE((c.snapshot().confirmed.volume == 8 && c.snapshot().volume.pending == 1));
    REQUIRE((!c.snapshot().submitted && c.snapshot().volume.visible_badge() == ParameterBadge::None));
    c.set_volume_level(3);
    REQUIRE(c.snapshot().volume.visible_badge() == ParameterBadge::Applied);
    c.set_speed_level(4);
    w.port->writes.clear();
    REQUIRE(c.apply_speed());
    w.ack_steps(4);
    REQUIRE((w.port->writes == std::vector<Bytes>{status_query_frame(), text_frame("[t9]"),
                                             text_frame("[m56]"), text_frame("[s30]")}));
    REQUIRE((c.snapshot().confirmed.speed == 30 && c.snapshot().speed.visible_badge() == ParameterBadge::Applied));
}

TEST_CASE("sound_combines_settings_and_keeps_confirmed_values_on_failure" * doctest::test_suite("controller"))
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    REQUIRE(c.snapshot().pending_sound == SoundSelection{56, 3});
    REQUIRE(!c.set_sound_selection({256, 4}));
    REQUIRE(!c.set_sound_selection({51, 5}));
    REQUIRE((c.set_sound_selection({51, 4}) && c.apply_sound()));
    REQUIRE(c.snapshot().submitted == Configuration{2, 6, 10, 51});
    w.ack_steps(2);
    REQUIRE((w.port->writes == std::vector<Bytes>{status_query_frame(), text_frame("[t10][m51]")}));
    REQUIRE(c.snapshot().confirmed == Configuration{2, 6, 10, 51});
    REQUIRE(c.set_sound_selection({54, 0}));
    c.reset_sound_selection();
    REQUIRE(c.snapshot().pending_sound == SoundSelection{51, 4});
    REQUIRE(w.port->writes.size() == 2);
    REQUIRE((c.set_sound_selection({54, 0}) && c.apply_sound()));
    w.port->reject_writes = true;
    w.ack();
    REQUIRE(!w.port->is_open());
    REQUIRE(c.snapshot().confirmed == Configuration{2, 6, 10, 51});
    w.port->reject_writes = false;
    REQUIRE(c.open_port());
    REQUIRE(c.send_speech());
    w.clock.advance(FrameGapMs);
    w.ack_steps(3);
    REQUIRE(w.port->writes[3] == text_frame("[t10]"));
    REQUIRE(w.port->writes[4] == text_frame("[m51]"));
    Workflow restarted(c.snapshot().preferences);
    REQUIRE(restarted.controller.snapshot().confirmed == Configuration{});
    REQUIRE(restarted.controller.snapshot().volume.pending == 0);
    REQUIRE(restarted.controller.snapshot().speed.pending == 0);
}

TEST_CASE("readback_preserves_raw_values_and_uses_confirmed_speed_for_wait_budget" * doctest::test_suite("controller"))
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    c.set_text(Bytes(40, 'a'));
    w.read(test::configuration_reply(8, 17, 9, 57));
    REQUIRE((w.port->writes == std::vector<Bytes>{read_configuration_frame()}));
    REQUIRE(c.snapshot().confirmed == Configuration{8, 17, 9, 57});
    REQUIRE((c.snapshot().volume.pending == 3 && c.snapshot().speed.pending == 2));
    REQUIRE(c.snapshot().volume.visible_badge() == ParameterBadge::Read);
    REQUIRE(c.snapshot().speed.visible_badge() == ParameterBadge::Read);
    REQUIRE((!c.snapshot().notice.contains("语速 17") && !c.snapshot().notice.contains("[s17]")));
    REQUIRE(c.snapshot().pending_sound == SoundSelection{57, 3});

    const auto check_speech = [&](int budget) {
        w.port->writes.clear();
        REQUIRE(c.send_speech());
        w.clock.advance(FrameGapMs);
        w.ack_steps(2);
        REQUIRE((w.port->writes[0] == text_frame("[t9]") && w.port->writes[1] == text_frame("[m57]")));
        REQUIRE(c.snapshot().speech_wait->budget_ms == budget);
        REQUIRE(c.snapshot().notice.contains("最多 " + std::to_string((budget + 999) / 1000) + " 秒"));
        w.ack();
    };
    c.set_speed_level(4);
    check_speech(17118);
    REQUIRE(c.apply_speed());
    w.ack_steps(4);
    check_speech(11000);
    c.set_speed_level(0);
    REQUIRE(c.apply_speed());
    w.port->feed("\x45");
    REQUIRE(!w.port->is_open());
    REQUIRE(c.open_port());
    check_speech(11000);
}

TEST_CASE("accepts_unknown_voice_and_failed_read_preserves_state" * doctest::test_suite("controller"))
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    w.read(test::configuration_reply(0, 1, 10, 79));
    REQUIRE((c.snapshot().volume.pending == 0 && c.snapshot().speed.pending == 0));
    REQUIRE(c.snapshot().pending_sound == SoundSelection{79, 4});
    REQUIRE(voice_id_label(c.snapshot().confirmed.voice_id) == "模块音色 · ID 79");
    c.set_volume_level(2);
    c.set_speed_level(3);
    w.read(test::configuration_reply(11, 30, 2, 3));
    REQUIRE((!c.snapshot().connected() && !c.snapshot().can_operate()));
    REQUIRE((c.snapshot().volume.pending == 2 && c.snapshot().speed.pending == 3));
    REQUIRE(c.snapshot().confirmed == Configuration{0, 1, 10, 79});
    REQUIRE((c.open_port() && c.send_speech()));
    w.ack_steps(3);
    REQUIRE(w.port->writes[2] == text_frame("[t10]"));
    REQUIRE(w.port->writes[3] == text_frame("[m79]"));
}

TEST_CASE("configuration_deadline_and_normal_timeout_disconnect_without_retry" * doctest::test_suite("controller"))
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    REQUIRE(c.read_configuration());
    w.port->feed("\x4f");
    w.clock.advance(1999);
    REQUIRE((c.snapshot().connected() && c.snapshot().busy()));
    w.clock.advance(1);
    REQUIRE((!c.snapshot().connected() && c.snapshot().notice.contains("读取配置超时")));
    REQUIRE((w.port->writes == std::vector<Bytes>{read_configuration_frame()}));
    REQUIRE((c.open_port() && c.test_connection()));
    w.clock.advance(999);
    REQUIRE(c.snapshot().busy());
    w.clock.advance(1);
    REQUIRE((!c.snapshot().connected() && c.snapshot().notice.contains("超时")));
    w.port->feed("\x4f");
    w.clock.advance(5000);
    REQUIRE((w.port->writes == std::vector<Bytes>{read_configuration_frame(), status_query_frame()}));
    REQUIRE((w.port->open_attempts == 2 && w.port->close_count == 2));
}

TEST_CASE("speech_deadline_uses_raw_readback_and_writes_no_retry" * doctest::test_suite("controller"))
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    w.read(test::configuration_reply(8, 17, 9, 56));
    c.set_text(Bytes(40, 'a'));
    REQUIRE(c.send_speech());
    w.ack_steps(2);
    REQUIRE(c.snapshot().speech_wait->budget_ms == 17118);
    w.clock.advance(17117);
    REQUIRE((c.snapshot().connected() && c.snapshot().speech_wait->elapsed_ms == 17000));
    w.clock.advance(1);
    REQUIRE((!c.snapshot().connected() && !c.snapshot().speech_wait));
    REQUIRE(c.snapshot().notice.contains("可能仍在合成"));
    w.port->feed("\x4f");
    w.clock.advance(1000);
    REQUIRE((w.port->writes.size() == 4 && w.port->close_count == 1));
}

TEST_CASE("open_failure_unplug_refresh_and_reappearance" * doctest::test_suite("controller"))
{
    Workflow w;
    auto& c = w.controller;
    REQUIRE(c.select_port("COM3"));
    w.port->fail_open = true;
    REQUIRE((!c.open_port() && !c.snapshot().can_send() && c.snapshot().can_open()));
    REQUIRE((c.snapshot().notice.contains("端口被占用") && w.port->writes.empty()));
    w.port->fail_open = false;
    REQUIRE((c.open_port() && c.send_speech()));
    w.ack_steps(2);
    const auto old_handler = w.port->capture_handler();
    w.port->unplug();
    REQUIRE((!c.snapshot().connected() && !c.snapshot().busy() && !c.snapshot().speech_wait));
    REQUIRE(c.snapshot().notice.contains("连接中断"));
    w.port->buffer("\x4f");
    REQUIRE((c.open_port() && c.send_speech()));
    w.clock.advance(FrameGapMs);
    old_handler(ISerialTransport::Event::Error);
    w.clock.advance(60);
    REQUIRE((c.snapshot().busy() && w.port->writes.size() == 4));
    w.ack_steps(3);
    REQUIRE((w.port->writes.size() == 6 && c.snapshot().can_send()));

    c.update_ports({{"COM11", "UART"}});
    REQUIRE((!w.port->is_open() && !c.snapshot().can_send()));
    REQUIRE((c.snapshot().tone == NoticeTone::Error && c.snapshot().notice.contains("设备已拔出")));
    c.update_ports({});
    REQUIRE(!c.snapshot().can_open());
    c.update_ports({{"COM3", "USB"}, {"COM11", "UART"}});
    REQUIRE(c.snapshot().selected_port == "COM3");
    REQUIRE(c.snapshot().hotplug_notice == "检测到串口设备，可点击打开");
    REQUIRE((c.snapshot().notice.contains("设备已拔出") && !w.port->is_open() && w.port->writes.size() == 6));
}

TEST_CASE("stale_wait_timer_cannot_replace_new_operation_notice" * doctest::test_suite("controller"))
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    REQUIRE(c.send_speech());
    w.ack_steps(2);
    w.clock.advance(500);
    c.close_port();
    REQUIRE((c.open_port() && c.test_connection()));
    const auto notice = c.snapshot().notice;
    w.clock.advance(500);
    REQUIRE((c.snapshot().operation == Operation::Test && !c.snapshot().speech_wait));
    REQUIRE(c.snapshot().notice == notice);
    w.ack_steps(3);
    REQUIRE(c.snapshot().can_send());
}

TEST_CASE("preferences_select_port_and_manage_phrases" * doctest::test_suite("controller"))
{
    UiPreferences preferences;
    preferences.remember_preferred_port = true;
    preferences.preferred_port = "COM3";
    Workflow w(preferences);
    auto& c = w.controller;
    REQUIRE(c.snapshot().selected_port == "COM3");
    REQUIRE(c.open_port());
    REQUIRE(c.add_quick_phrase("常用短语"));
    REQUIRE((!c.add_quick_phrase("常用短语") && !c.add_quick_phrase("🙂")));
    REQUIRE((c.snapshot().preferences.quick_phrases == std::vector<std::string>{"常用短语"}));
    REQUIRE(c.send_speech());
    w.ack_steps(3);
    REQUIRE(c.snapshot().preferences.recent_history.size() == 1);
    c.clear_recent_history();
    REQUIRE(c.snapshot().preferences.recent_history.empty());
    preferences.remember_preferred_port = false;
    c.set_preferences(preferences);
    REQUIRE(c.snapshot().preferences.preferred_port.empty());
}

TEST_CASE("state_callback_can_close_and_reopen_during_progress" * doctest::test_suite("controller"))
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    bool restarted = false;
    c.set_state_changed([&](UiState state) {
        if (!restarted && state.operation == Operation::Test && state.tone == NoticeTone::Busy) {
            restarted = true;
            c.close_port();
            REQUIRE((c.open_port() && c.send_speech()));
        }
    });
    REQUIRE(c.test_connection());
    REQUIRE((restarted && c.snapshot().operation == Operation::Speech));
    w.ack_steps(3);
    REQUIRE((w.port->writes == std::vector<Bytes>{text_frame("[t9]"), text_frame("[m56]"),
                                             text_frame("\xd6\xd0\xce\xc4" "ABC")}));
    REQUIRE(c.snapshot().can_send());
}

TEST_CASE("bluetooth_preference_reenumerates_ports_immediately" * doctest::test_suite("controller"))
{
    auto transport = std::make_shared<test::MemoryTransport>();
    test::FakeScheduler scheduler;
    std::vector<bool> filters;
    TtsController controller(transport, scheduler, {}, {}, [&](bool include_bluetooth) {
        filters.push_back(include_bluetooth);
        auto ports = std::vector<PortInfo>{{"COM2", "USB"}};
        if (include_bluetooth)
            ports.push_back({"COM8", "Bluetooth"});
        return ports;
    });
    controller.refresh_ports();
    REQUIRE(controller.snapshot().ports.size() == 1);
    controller.set_show_bluetooth_ports(true);
    REQUIRE(controller.snapshot().preferences.show_bluetooth_ports);
    REQUIRE(controller.snapshot().ports.size() == 2);
    controller.set_show_bluetooth_ports(true);
    controller.set_show_bluetooth_ports(false);
    REQUIRE(!controller.snapshot().preferences.show_bluetooth_ports);
    REQUIRE(controller.snapshot().ports.size() == 1);
    REQUIRE((filters == std::vector{false, true, false}));
}

TEST_CASE("bluetooth_filter_keeps_active_speech_until_the_device_disappears" * doctest::test_suite("controller"))
{
    auto port = std::make_shared<test::MemoryTransport>();
    test::FakeScheduler clock;
    bool present = true;
    TtsController controller(port, clock, {}, {}, [&](bool include_bluetooth) {
        std::vector<PortInfo> result{{"COM2", "USB"}};
        if (present && include_bluetooth)
            result.push_back({"COM8", "Bluetooth"});
        return result;
    });
    controller.set_show_bluetooth_ports(true);
    REQUIRE(controller.select_port("COM8"));
    REQUIRE(controller.open_port());
    controller.set_text("播报");
    REQUIRE(controller.send_speech());
    controller.set_show_bluetooth_ports(false);
    controller.refresh_ports();
    CHECK(controller.snapshot().connected_port == "COM8");
    CHECK(controller.snapshot().selected_port == "COM8");
    CHECK(controller.snapshot().operation == Operation::Speech);
    CHECK(port->close_count == 0);
    for (int step = 0; step < 3; ++step) {
        port->feed("\x4f");
        clock.advance(FrameGapMs);
    }
    CHECK(port->writes.size() == 3);
    CHECK((controller.snapshot().preferences.recent_history == std::vector<std::string>{"播报"}));
    present = false;
    controller.refresh_ports();
    CHECK_FALSE(controller.snapshot().connected());
    CHECK(controller.snapshot().selected_port == "COM2");
    CHECK(port->close_count == 1);
}

TEST_CASE("failed_port_scan_retains_connection_and_invalid_utf8_is_ignored" * doctest::test_suite("controller"))
{
    auto port = std::make_shared<test::MemoryTransport>();
    test::FakeScheduler clock;
    const std::vector<PortInfo> valid{{"COM2", "UART"}};
    std::optional<std::vector<PortInfo>> ports = {{{"COM2", "UART"}, {"\xff", "name"}, {"COM9", "\xc0\xaf"}}};
    TtsController controller(port, clock, {}, {}, [&](bool) { return ports; });
    controller.refresh_ports();
    REQUIRE(controller.snapshot().ports == valid);
    REQUIRE(controller.open_port());
    ports.reset();
    controller.refresh_ports();
    CHECK(controller.snapshot().ports == valid);
    CHECK(controller.snapshot().connected());
    ports.emplace();
    controller.refresh_ports();
    CHECK(controller.snapshot().ports.empty());
    CHECK_FALSE(controller.snapshot().connected());
}

TEST_CASE("synchronous_callbacks_can_destroy_the_controller" * doctest::test_suite("controller"))
{
    auto port = std::make_shared<test::MemoryTransport>();
    test::FakeScheduler clock;
    int enumerations = 0;
    auto controller = std::make_unique<TtsController>(port, clock, UiPreferences{}, TtsController::StateChanged{},
        [&](bool) {
            ++enumerations;
            return std::vector<PortInfo>{{"COM2", "UART"}};
        });
    controller->refresh_ports();
    REQUIRE(controller->open_port());
    SUBCASE("during transaction start")
    {
        controller->set_state_changed([&](UiState state) {
            if (state.busy())
                controller.reset();
        });
        CHECK(controller->test_connection());
    }
    SUBCASE("before a filter refresh")
    {
        controller->set_state_changed([&](UiState state) {
            if (state.preferences.show_bluetooth_ports)
                controller.reset();
        });
        controller->set_show_bluetooth_ports(true);
    }
    CHECK_FALSE(controller);
    clock.advance(10000);
    CHECK(enumerations == 1);
    CHECK(port->writes.empty());
    CHECK_FALSE(port->is_open());
}
