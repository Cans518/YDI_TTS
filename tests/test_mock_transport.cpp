#include "app/mock_transport.hpp"
#include "support/device_reply.hpp"
#include "support/fake_scheduler.hpp"

#include <doctest/doctest.h>

#include <algorithm>

using namespace ydi;
using ydi::app::MockTransport;

TEST_SUITE("mock") {

TEST_CASE("COM7 acknowledges updates and reads back the module registers")
{
    test::FakeScheduler clock;
    MockTransport port(clock);
    REQUIRE(port.open("COM7", {}));

    const auto exchange = [&](ByteView frame, ISerialTransport::WriteId id, Milliseconds delay, ByteView expected) {
        REQUIRE(port.write(frame, id) == static_cast<std::ptrdiff_t>(frame.size()));
        clock.advance(delay - 1);
        CHECK(port.read_available().empty());
        clock.advance(1);
        const auto reply = port.read_available();
        REQUIRE(reply.size() == 1);
        CHECK(reply.front().after_write == id);
        CHECK(reply.front().bytes == expected);
    };

    exchange(read_configuration_frame(), 1, 60, test::configuration_reply(8, 17, 9, 57));
    exchange(status_query_frame(), 2, 40, "\x4f");
    exchange(text_frame("[v10]"), 3, 40, "\x4f");
    exchange(text_frame("[s30]"), 4, 40, "\x4f");
    exchange(text_frame("[t4][m51]"), 5, 40, "\x4f");
    port.close();
    REQUIRE(port.open("COM7", {}));
    exchange(read_configuration_frame(), 6, 60, test::configuration_reply(10, 30, 4, 51));
}

TEST_CASE("COM8 rejects commands and the controller closes the connection")
{
    test::FakeScheduler clock;
    const auto port = std::make_shared<MockTransport>(clock);
    TtsController controller(port, clock, {}, {}, MockTransport::enumerate_ports);
    controller.refresh_ports();
    REQUIRE(controller.select_port("COM8"));
    REQUIRE(controller.open_port());
    REQUIRE(controller.test_connection());
    clock.advance(39);
    CHECK(controller.snapshot().busy());
    clock.advance(1);
    CHECK_FALSE(controller.snapshot().connected());
    CHECK_FALSE(port->is_open());
    CHECK(controller.snapshot().notice.find("模块拒绝了命令") != std::string::npos);
    const auto& frames = controller.frame_log().entries();
    REQUIRE(frames.size() == 2);
    CHECK(frames.back().direction == FrameDirection::Rx);
    CHECK(frames.back().bytes == "\x45");
}

TEST_CASE("COM9 returns no bytes and the controller times out and closes the connection")
{
    test::FakeScheduler clock;
    const auto port = std::make_shared<MockTransport>(clock);
    TtsController controller(port, clock, {}, {}, MockTransport::enumerate_ports);
    controller.refresh_ports();
    REQUIRE(controller.select_port("COM9"));
    REQUIRE(controller.open_port());
    REQUIRE(controller.test_connection());
    clock.advance(NormalTimeoutMs - 1);
    CHECK(port->read_available().empty());
    CHECK(controller.snapshot().busy());
    clock.advance(1);
    CHECK_FALSE(controller.snapshot().connected());
    CHECK_FALSE(port->is_open());
    CHECK(controller.snapshot().notice.find("超时") != std::string::npos);
    CHECK(controller.frame_log().entries().size() == 1);
}

TEST_CASE("COM12 follows the Bluetooth visibility preference")
{
    test::FakeScheduler clock;
    const auto port = std::make_shared<MockTransport>(clock);
    TtsController controller(port, clock, {}, {}, MockTransport::enumerate_ports);
    const auto default_ports = MockTransport::enumerate_ports();
    REQUIRE(default_ports.size() == 3);
    CHECK_FALSE(std::ranges::contains(default_ports, "COM12", &PortInfo::name));
    CHECK(std::ranges::contains(MockTransport::enumerate_ports(true), "COM12", &PortInfo::name));

    controller.refresh_ports();
    CHECK(controller.snapshot().selected_port == "COM7");
    CHECK_FALSE(controller.select_port("COM12"));
    controller.set_show_bluetooth_ports(true);
    REQUIRE(controller.select_port("COM12"));
    REQUIRE(controller.open_port());
    controller.set_show_bluetooth_ports(false);
    CHECK(controller.snapshot().connected());
    CHECK(controller.snapshot().connected_port == "COM12");
    controller.close_port();
    controller.refresh_ports();
    CHECK_FALSE(controller.snapshot().connected());
    CHECK_FALSE(std::ranges::contains(controller.snapshot().ports, "COM12", &PortInfo::name));
    CHECK_FALSE(controller.select_port("COM12"));
}

#ifdef _WIN32
TEST_CASE("speech waits across ticks, accepts edits, and cancels stale replies on close")
{
    test::FakeScheduler clock;
    const auto port = std::make_shared<MockTransport>(clock);
    TtsController controller(port, clock, {}, {}, MockTransport::enumerate_ports);
    controller.refresh_ports();
    REQUIRE(controller.open_port());
    const std::string speech(40, 'a');
    controller.set_text(speech);
    REQUIRE(controller.send_speech());
    CHECK(controller.snapshot().send_label() == "准备中");
    clock.advance(2 * (40 + FrameGapMs));
    CHECK(controller.snapshot().send_label() == "等待中");
    controller.set_text("next text");
    clock.advance(2000);
    REQUIRE(controller.snapshot().speech_wait.has_value());
    CHECK(controller.snapshot().speech_wait->elapsed_ms == 2000);
    clock.advance(600);
    CHECK(controller.snapshot().notice == "播报指令已送达，模块开始合成。");
    CHECK(controller.snapshot().text == "next text");
    REQUIRE(controller.snapshot().preferences.recent_history == std::vector<std::string>{speech});

    REQUIRE(controller.send_speech());
    clock.advance(2 * (40 + FrameGapMs));
    REQUIRE(controller.snapshot().speech_wait.has_value());
    controller.close_port();
    REQUIRE(controller.open_port());
    REQUIRE(controller.read_configuration());
    clock.advance(2 * ReadConfigurationTimeoutMs);
    CHECK(controller.snapshot().notice == "配置已读取。");
    CHECK(controller.snapshot().preferences.recent_history == std::vector<std::string>{speech});
    CHECK(controller.frame_log().entries().size() == 13);
}
#endif

}
