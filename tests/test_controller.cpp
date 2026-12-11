#include "support/fake_scheduler.hpp"
#include "support/memory_transport.hpp"
#include "support/test.hpp"

#include "core/tts_controller.hpp"

using namespace ydi;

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
        CHECK(controller.select_port("COM3"));
        CHECK(controller.open_port());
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
        CHECK(controller.read_configuration());
        port->feed(reply);
        clock.advance(FrameGapMs);
    }
};

}

TEST(controller, open_writes_zero_and_connection_test_writes_three)
{
    Workflow w;
    auto& c = w.controller;
    CHECK(!c.snapshot().can_send());
    CHECK(!c.apply_sound() && !c.read_configuration());
    CHECK(w.port->writes.empty());
    const auto count = w.snapshots.size();
    c.update_ports({{"COM11", "UART"}, {"COM3", "USB"}});
    CHECK(w.snapshots.size() == count);
    c.update_ports({{"COM3", "USB new"}, {"COM11", "UART"}});
    CHECK(w.snapshots.size() == count + 1);
    w.open();
    CHECK(w.port->settings == SerialSettings{115200, 8, 1, SerialSettings::Parity::None,
                                           SerialSettings::FlowControl::None});
    CHECK(w.port->writes.empty());
    CHECK(c.snapshot().connected() && c.snapshot().can_send() && !c.snapshot().can_open());
    CHECK(!c.select_port("COM11"));
    CHECK(c.snapshot().focus_text_request == 1);
    CHECK(c.snapshot().connection_detail().contains("端口已打开"));
    CHECK(!c.snapshot().last_module_response_ms);
    CHECK(c.test_connection());
    CHECK(!c.snapshot().can_operate() && !c.send_speech());
    w.clock.advance(12);
    w.port->feed("\x4f");
    CHECK(c.snapshot().last_module_response_ms == 12);
    CHECK(c.snapshot().connection_detail() == "最近模块响应时间");
    w.clock.advance(FrameGapMs);
    w.ack_steps(2);
    CHECK(w.port->writes == std::vector<Bytes>{status_query_frame(), text_frame("[t9]"), text_frame("[m56]")});
    CHECK(c.snapshot().can_send() && c.snapshot().tone == NoticeTone::Success);
    CHECK(c.frame_log().copy_text().contains("0 ms TX FD 00 01 21"));
    c.clear_frame_log();
    CHECK(c.frame_log().entries().empty());
    c.close_port();
    CHECK(!c.snapshot().last_module_response_ms && c.snapshot().can_open());
}

TEST(controller, speech_wait_monotonic_and_editor_independent)
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    CHECK(c.send_speech());
    CHECK(c.snapshot().send_label() == "准备中");
    w.ack_steps(2);
    CHECK(c.snapshot().send_label() == "等待中");
    CHECK(c.snapshot().speech_wait->budget_ms == 10000);
    CHECK(w.port->writes == std::vector<Bytes>{text_frame("[t9]"), text_frame("[m56]"),
                                             text_frame("\xd6\xd0\xce\xc4" "ABC")});
    w.clock.advance(999);
    CHECK(c.snapshot().speech_wait->elapsed_ms == 0);
    w.clock.advance(1);
    CHECK(c.snapshot().speech_wait->elapsed_ms == 1000);
    CHECK(c.snapshot().notice.contains("已等待 1 秒"));
    c.set_text("下一段文本");
    CHECK(w.port->writes.back() == text_frame("\xd6\xd0\xce\xc4" "ABC"));
    CHECK(!c.send_speech() && !c.read_configuration());
    w.ack();
    CHECK(c.snapshot().text == "下一段文本");
    CHECK(c.snapshot().can_send() && c.snapshot().send_label() == "发送");
    CHECK(!c.snapshot().speech_wait);
    CHECK(c.snapshot().preferences.recent_history == std::vector<std::string>{"中文ABC"});
    const auto completed = c.snapshot().notice;
    w.clock.advance(1100);
    CHECK(c.snapshot().notice == completed);
}

TEST(controller, long_speech_acceptance_rejection_and_close)
{
    for (const auto [bytes, outcome] : {std::pair{40, 0}, {500, 0}, {40, 1}, {40, 2}}) {
        Workflow w;
        w.open();
        auto& c = w.controller;
        std::string chinese;
        for (int index = 0; index < bytes / 2; ++index)
            chinese += "中";
        c.set_text(chinese);
        CHECK(c.send_speech());
        w.ack_steps(2);
        w.clock.advance(1200);
        CHECK(c.snapshot().busy() && w.port->is_open());
        CHECK(w.port->writes.size() == 3);
        CHECK(w.port->writes.back().size() == static_cast<std::size_t>(bytes + 5));
        CHECK(!c.send_speech());
        if (outcome == 2)
            c.close_port();
        else
            w.port->feed(outcome == 0 ? "\x4f" : "\x45");
        w.clock.advance(FrameGapMs);
        CHECK(!c.snapshot().busy() && !c.snapshot().speech_wait);
        CHECK(w.port->is_open() == (outcome == 0));
        CHECK(c.snapshot().can_send() == (outcome == 0));
        CHECK(c.snapshot().preferences.recent_history.size() == (outcome == 0 ? 1U : 0U));
    }
}

TEST(controller, text_validation_and_recovery_after_success)
{
    Workflow w;
    auto& c = w.controller;
    c.set_text("🙂");
    CHECK(!c.send_speech() && c.snapshot().validation_notice);
    CHECK(c.snapshot().focus_text_request == 1 && w.port->writes.empty());
    w.open();
    CHECK(!c.send_speech());
    CHECK(c.snapshot().focus_text_request == 3);
    CHECK(c.snapshot().validation_notice && c.snapshot().notice.contains("不支持"));
    c.set_text("有效文本");
    CHECK(c.snapshot().can_send() && c.snapshot().notice.contains("已就绪"));
    c.set_text("🙂");
    c.set_text("");
    CHECK(!c.snapshot().can_send() && c.snapshot().notice.contains("请输入"));
    std::string long_text;
    for (int index = 0; index < 251; ++index)
        long_text += "中";
    c.set_text(long_text);
    CHECK(c.snapshot().byte_count_label() == "502/500 字节" && !c.snapshot().can_send());
    c.set_text("恢复发送");
    CHECK(c.send_speech());
    c.set_text("🙂");
    CHECK(c.snapshot().tone == NoticeTone::Busy);
    w.ack_steps(3);
    CHECK(c.snapshot().validation_notice && c.snapshot().notice.contains("不支持"));
    CHECK(!c.snapshot().can_send());
    c.set_text("继续播报");
    CHECK(c.snapshot().can_send() && !c.snapshot().validation_notice);
}

TEST(controller, applied_levels_use_submitted_values_and_preserve_pending_edits)
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    CHECK(c.snapshot().confirmed == Configuration{});
    c.set_volume_level(3);
    CHECK(c.apply_volume());
    CHECK(c.snapshot().submitted->volume == 8 && c.snapshot().confirmed.volume == 2);
    c.set_volume_level(1);
    w.ack_steps(4);
    CHECK(w.port->writes == std::vector<Bytes>{status_query_frame(), text_frame("[t9]"),
                                             text_frame("[m56]"), text_frame("[v8]")});
    CHECK(c.snapshot().confirmed.volume == 8 && c.snapshot().volume.pending == 1);
    CHECK(!c.snapshot().submitted && c.snapshot().volume.visible_badge() == ParameterBadge::None);
    c.set_volume_level(3);
    CHECK(c.snapshot().volume.visible_badge() == ParameterBadge::Applied);
    c.set_speed_level(4);
    w.port->writes.clear();
    CHECK(c.apply_speed());
    w.ack_steps(4);
    CHECK(w.port->writes == std::vector<Bytes>{status_query_frame(), text_frame("[t9]"),
                                             text_frame("[m56]"), text_frame("[s30]")});
    CHECK(c.snapshot().confirmed.speed == 30 && c.snapshot().speed.visible_badge() == ParameterBadge::Applied);
}

TEST(controller, sound_combines_settings_and_keeps_confirmed_values_on_failure)
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    CHECK(c.snapshot().pending_sound == SoundSelection{56, 3});
    CHECK(!c.set_sound_selection({256, 4}));
    CHECK(!c.set_sound_selection({51, 5}));
    CHECK(c.set_sound_selection({51, 4}) && c.apply_sound());
    CHECK(c.snapshot().submitted == Configuration{2, 6, 10, 51});
    w.ack_steps(2);
    CHECK(w.port->writes == std::vector<Bytes>{status_query_frame(), text_frame("[t10][m51]")});
    CHECK(c.snapshot().confirmed == Configuration{2, 6, 10, 51});
    CHECK(c.set_sound_selection({54, 0}));
    c.reset_sound_selection();
    CHECK(c.snapshot().pending_sound == SoundSelection{51, 4});
    CHECK(w.port->writes.size() == 2);
    CHECK(c.set_sound_selection({54, 0}) && c.apply_sound());
    w.port->reject_writes = true;
    w.ack();
    CHECK(!w.port->is_open());
    CHECK(c.snapshot().confirmed == Configuration{2, 6, 10, 51});
    w.port->reject_writes = false;
    CHECK(c.open_port());
    CHECK(c.send_speech());
    w.clock.advance(FrameGapMs);
    w.ack_steps(3);
    CHECK(w.port->writes[3] == text_frame("[t10]"));
    CHECK(w.port->writes[4] == text_frame("[m51]"));
    Workflow restarted(c.snapshot().preferences);
    CHECK(restarted.controller.snapshot().confirmed == Configuration{});
    CHECK(restarted.controller.snapshot().volume.pending == 0);
    CHECK(restarted.controller.snapshot().speed.pending == 0);
}

TEST(controller, readback_preserves_raw_values_and_uses_confirmed_speed_for_wait_budget)
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    c.set_text(Bytes(40, 'a'));
    w.read(test::configuration_reply(8, 17, 9, 57));
    CHECK(w.port->writes == std::vector<Bytes>{read_configuration_frame()});
    CHECK(c.snapshot().confirmed == Configuration{8, 17, 9, 57});
    CHECK(c.snapshot().volume.pending == 3 && c.snapshot().speed.pending == 2);
    CHECK(c.snapshot().volume.visible_badge() == ParameterBadge::Read);
    CHECK(c.snapshot().speed.visible_badge() == ParameterBadge::Read);
    CHECK(!c.snapshot().notice.contains("语速 17") && !c.snapshot().notice.contains("[s17]"));
    CHECK(c.snapshot().pending_sound == SoundSelection{57, 3});

    const auto check_speech = [&](int budget) {
        w.port->writes.clear();
        CHECK(c.send_speech());
        w.clock.advance(FrameGapMs);
        w.ack_steps(2);
        CHECK(w.port->writes[0] == text_frame("[t9]") && w.port->writes[1] == text_frame("[m57]"));
        CHECK(c.snapshot().speech_wait->budget_ms == budget);
        CHECK(c.snapshot().notice.contains("最多 " + std::to_string((budget + 999) / 1000) + " 秒"));
        w.ack();
    };
    c.set_speed_level(4);
    check_speech(17118);
    CHECK(c.apply_speed());
    w.ack_steps(4);
    check_speech(11000);
    c.set_speed_level(0);
    CHECK(c.apply_speed());
    w.port->feed("\x45");
    CHECK(!w.port->is_open());
    CHECK(c.open_port());
    check_speech(11000);
}

TEST(controller, accepts_unknown_voice_and_failed_read_preserves_state)
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    w.read(test::configuration_reply(0, 1, 10, 79));
    CHECK(c.snapshot().volume.pending == 0 && c.snapshot().speed.pending == 0);
    CHECK(c.snapshot().pending_sound == SoundSelection{79, 4});
    CHECK(voice_id_label(c.snapshot().confirmed.voice_id) == "模块音色 · ID 79");
    c.set_volume_level(2);
    c.set_speed_level(3);
    w.read(test::configuration_reply(11, 30, 2, 3));
    CHECK(!c.snapshot().connected() && !c.snapshot().can_operate());
    CHECK(c.snapshot().volume.pending == 2 && c.snapshot().speed.pending == 3);
    CHECK(c.snapshot().confirmed == Configuration{0, 1, 10, 79});
    CHECK(c.open_port() && c.send_speech());
    w.ack_steps(3);
    CHECK(w.port->writes[2] == text_frame("[t10]"));
    CHECK(w.port->writes[3] == text_frame("[m79]"));
}

TEST(controller, configuration_deadline_and_normal_timeout_disconnect_without_retry)
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    CHECK(c.read_configuration());
    w.port->feed("\x4f");
    w.clock.advance(1999);
    CHECK(c.snapshot().connected() && c.snapshot().busy());
    w.clock.advance(1);
    CHECK(!c.snapshot().connected() && c.snapshot().notice.contains("读取配置超时"));
    CHECK(w.port->writes == std::vector<Bytes>{read_configuration_frame()});
    CHECK(c.open_port() && c.test_connection());
    w.clock.advance(999);
    CHECK(c.snapshot().busy());
    w.clock.advance(1);
    CHECK(!c.snapshot().connected() && c.snapshot().notice.contains("超时"));
    w.port->feed("\x4f");
    w.clock.advance(5000);
    CHECK(w.port->writes == std::vector<Bytes>{read_configuration_frame(), status_query_frame()});
    CHECK(w.port->open_attempts == 2 && w.port->close_count == 2);
}

TEST(controller, speech_deadline_uses_raw_readback_and_writes_no_retry)
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    w.read(test::configuration_reply(8, 17, 9, 56));
    c.set_text(Bytes(40, 'a'));
    CHECK(c.send_speech());
    w.ack_steps(2);
    CHECK(c.snapshot().speech_wait->budget_ms == 17118);
    w.clock.advance(17117);
    CHECK(c.snapshot().connected() && c.snapshot().speech_wait->elapsed_ms == 17000);
    w.clock.advance(1);
    CHECK(!c.snapshot().connected() && !c.snapshot().speech_wait);
    CHECK(c.snapshot().notice.contains("可能仍在合成"));
    w.port->feed("\x4f");
    w.clock.advance(1000);
    CHECK(w.port->writes.size() == 4 && w.port->close_count == 1);
}

TEST(controller, open_failure_unplug_refresh_and_reappearance)
{
    Workflow w;
    auto& c = w.controller;
    CHECK(c.select_port("COM3"));
    w.port->fail_open = true;
    CHECK(!c.open_port() && !c.snapshot().can_send() && c.snapshot().can_open());
    CHECK(c.snapshot().notice.contains("端口被占用") && w.port->writes.empty());
    w.port->fail_open = false;
    CHECK(c.open_port() && c.send_speech());
    w.ack_steps(2);
    const auto old_handler = w.port->capture_handler();
    w.port->unplug();
    CHECK(!c.snapshot().connected() && !c.snapshot().busy() && !c.snapshot().speech_wait);
    CHECK(c.snapshot().notice.contains("连接中断"));
    w.port->buffer("\x4f");
    CHECK(c.open_port() && c.send_speech());
    w.clock.advance(FrameGapMs);
    old_handler(ISerialTransport::Event::Error);
    w.clock.advance(60);
    CHECK(c.snapshot().busy() && w.port->writes.size() == 4);
    w.ack_steps(3);
    CHECK(w.port->writes.size() == 6 && c.snapshot().can_send());

    c.update_ports({{"COM11", "UART"}});
    CHECK(!w.port->is_open() && !c.snapshot().can_send());
    CHECK(c.snapshot().tone == NoticeTone::Error && c.snapshot().notice.contains("设备已拔出"));
    c.update_ports({});
    CHECK(!c.snapshot().can_open());
    c.update_ports({{"COM3", "USB"}, {"COM11", "UART"}});
    CHECK(c.snapshot().selected_port == "COM3");
    CHECK(c.snapshot().hotplug_notice == "设备已出现，可打开");
    CHECK(c.snapshot().notice.contains("设备已拔出") && !w.port->is_open() && w.port->writes.size() == 6);
}

TEST(controller, stale_wait_timer_cannot_replace_new_operation_notice)
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    CHECK(c.send_speech());
    w.ack_steps(2);
    w.clock.advance(500);
    c.close_port();
    CHECK(c.open_port() && c.test_connection());
    const auto notice = c.snapshot().notice;
    w.clock.advance(500);
    CHECK(c.snapshot().operation == Operation::Test && !c.snapshot().speech_wait);
    CHECK(c.snapshot().notice == notice);
    w.ack_steps(3);
    CHECK(c.snapshot().can_send());
}

TEST(controller, preferences_select_port_and_manage_phrases)
{
    UiPreferences preferences;
    preferences.remember_preferred_port = true;
    preferences.preferred_port = "COM3";
    Workflow w(preferences);
    auto& c = w.controller;
    CHECK(c.snapshot().selected_port == "COM3");
    CHECK(c.open_port());
    CHECK(c.add_quick_phrase("常用短语"));
    CHECK(!c.add_quick_phrase("常用短语") && !c.add_quick_phrase("🙂"));
    CHECK(c.snapshot().preferences.quick_phrases == std::vector<std::string>{"常用短语"});
    CHECK(c.send_speech());
    w.ack_steps(3);
    CHECK(c.snapshot().preferences.recent_history.size() == 1);
    c.clear_recent_history();
    CHECK(c.snapshot().preferences.recent_history.empty());
    preferences.remember_preferred_port = false;
    c.set_preferences(preferences);
    CHECK(c.snapshot().preferences.preferred_port.empty());
}

TEST(controller, state_callback_can_close_and_reopen_during_progress)
{
    Workflow w;
    w.open();
    auto& c = w.controller;
    bool restarted = false;
    c.set_state_changed([&](UiState state) {
        if (!restarted && state.operation == Operation::Test && state.tone == NoticeTone::Busy) {
            restarted = true;
            c.close_port();
            CHECK(c.open_port() && c.send_speech());
        }
    });
    CHECK(c.test_connection());
    CHECK(restarted && c.snapshot().operation == Operation::Speech);
    w.ack_steps(3);
    CHECK(w.port->writes == std::vector<Bytes>{text_frame("[t9]"), text_frame("[m56]"),
                                             text_frame("\xd6\xd0\xce\xc4" "ABC")});
    CHECK(c.snapshot().can_send());
}
