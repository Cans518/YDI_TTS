#include "support/fake_scheduler.hpp"
#include "support/memory_transport.hpp"
#include "support/device_reply.hpp"

#include <doctest/doctest.h>

#include "core/serial_transaction.hpp"

using namespace ydi;

namespace {

using Reply = SerialTransaction::Reply;
using Step = SerialTransaction::Step;
const Step Read{read_configuration_frame(), "读取配置", Reply::Configuration};

struct Fixture {
    test::FakeScheduler clock;
    std::shared_ptr<test::MemoryTransport> port = std::make_shared<test::MemoryTransport>();
    FrameLog log;
    std::vector<std::pair<bool, std::string>> results;
    std::vector<int> waiting;
    std::function<void(std::string_view)> on_progress;
    std::function<void()> on_wait;
    std::function<void(bool)> on_finish;
    SerialTransaction transaction{port, clock, &log, {
        .progress = [this](std::string_view label, std::size_t, std::size_t) {
            if (on_progress)
                on_progress(label);
        },
        .waiting = [this](std::size_t, std::size_t, int timeout) {
            waiting.push_back(timeout);
            if (on_wait)
                on_wait();
        },
        .finished = [this](bool success, std::string message) {
            results.emplace_back(success, std::move(message));
            if (on_finish)
                on_finish(success);
        }
    }};

    Fixture() { REQUIRE(port->open()); }
};

}

TEST_CASE("synchronous_ack_rejection_and_write_faults" * doctest::test_suite("transaction"))
{
    struct Row {
        ByteView reply;
        std::optional<std::ptrdiff_t> accepted;
        bool write_error;
        bool success;
    };
    for (const auto& row : {Row{"\x4f", {}, false, true}, {"\x45", {}, false, false},
                            {"\x4f", 2, false, false}, {"\x4f", 0, false, false},
                            {"\x4f", {}, true, false}}) {
        Fixture f;
        f.port->accepted_bytes = row.accepted;
        f.port->reject_writes = row.write_error;
        f.port->on_write = [&](ByteView) { f.port->feed(row.reply); };
        REQUIRE(f.transaction.start({{"speech", "播报", Reply::SpeechAcknowledgement, 150}}));
        REQUIRE(f.waiting.empty());
        REQUIRE(f.results.size() == (row.success ? 0U : 1U));
        f.clock.advance(180);
        REQUIRE((f.results.size() == 1 && f.results.front().first == row.success));
        REQUIRE(!f.transaction.busy());
        if (row.accepted || row.write_error)
            REQUIRE(f.results.front().second.contains("写入失败"));
    }
}

TEST_CASE("fragmented_and_sticky_configuration_packets" * doctest::test_suite("transaction"))
{
    auto reply = test::configuration_reply(8, 17, 9, 79);
    reply[10] = '\x45';
    reply[11] = '\x5f';
    const auto skipped = "\x5e" + Bytes(12, '\x4f');
    for (std::size_t split = 1; split < reply.size(); ++split) {
        Fixture f;
        REQUIRE(f.transaction.start({Read}));
        f.port->feed("\x41\x4f\x52\x54\x4e" + skipped.substr(0, 7));
        f.port->feed(skipped.substr(7) + reply.substr(0, split));
        REQUIRE((f.transaction.busy() && f.transaction.response().empty()));
        f.port->feed(reply.substr(split) + reply + "\x4f");
        REQUIRE(f.transaction.response() == reply);
        f.clock.advance(34);
        REQUIRE(f.results.empty());
        f.clock.advance(1);
        REQUIRE((f.results.size() == 1 && f.results[0].first));
        REQUIRE((f.port->writes == std::vector<Bytes>{read_configuration_frame()}));
    }
}

TEST_CASE("framing_prevents_payload_ack_and_reject" * doctest::test_suite("transaction"))
{
    Fixture f;
    auto reply = test::configuration_reply(8, 17, 9, 79);
    reply[10] = '\x45';
    REQUIRE(f.transaction.start({{"set", "设置"}}));
    f.port->feed(reply.substr(0, 5));
    f.port->feed(reply.substr(5) + "\x5e" + Bytes(12, '\x4f'));
    f.clock.advance(50);
    REQUIRE(f.results.empty());
    f.port->feed("\x4f");
    f.clock.advance(FrameGapMs);
    REQUIRE((f.results.size() == 1 && f.results.back().first));

    REQUIRE(f.transaction.start({Read}, 30));
    f.port->feed("\x4f");
    f.port->feed(reply.substr(0, 10));
    f.clock.advance(30);
    REQUIRE((f.results.size() == 2 && !f.results.back().first && f.transaction.response().empty()));
    REQUIRE(f.transaction.start({Read}));
    f.clock.advance(FrameGapMs);
    f.port->feed(test::configuration_reply(11, 5, 5, 3));
    REQUIRE((f.results.size() == 3 && !f.results.back().first && f.transaction.response().empty()));
    REQUIRE(f.transaction.start({Read}));
    f.clock.advance(FrameGapMs);
    f.port->feed("\x45");
    REQUIRE((f.results.size() == 4 && !f.results.back().first));
    REQUIRE(f.results.back().second.contains("拒绝"));
}

TEST_CASE("sequence_discards_residual_bytes_and_logs_in_order" * doctest::test_suite("transaction"))
{
    Fixture f;
    bool heartbeat = false;
    f.port->buffer("\x4f");
    REQUIRE(f.transaction.start({{"first", "one"}, {"second", "two"}}));
    REQUIRE(!f.transaction.start({{"overlap", "overlap"}}));
    REQUIRE((f.port->writes == std::vector<Bytes>{"first"}));
    f.clock.schedule_after(0, [&] { heartbeat = true; });
    f.clock.advance(0);
    REQUIRE(heartbeat);
    f.port->feed("noise");
    f.port->feed("\x4f\x4f");
    f.port->buffer("\x4f");
    f.clock.advance(34);
    REQUIRE(f.port->writes.size() == 1);
    f.clock.advance(1);
    REQUIRE((f.port->writes == std::vector<Bytes>{"first", "second"}));
    REQUIRE(f.results.empty());
    f.port->feed("\x4f");
    f.clock.advance(34);
    REQUIRE(f.results.empty());
    f.clock.advance(1);
    REQUIRE((f.results.size() == 1 && f.results[0].first && !f.transaction.busy()));
    REQUIRE(f.log.entries().size() == 7);
    REQUIRE(f.log.entries()[0].direction == FrameDirection::Rx);
    REQUIRE(f.log.entries()[1].direction == FrameDirection::Tx);
    REQUIRE(f.log.entries()[1].hex() == "66 69 72 73 74");
    REQUIRE(f.log.entries()[5].timestamp_ms == 35);
    REQUIRE(f.log.copy_text().contains("35 ms RX 4F"));
}

TEST_CASE("timeout_overrides_and_failed_initialization_stop_the_sequence" * doctest::test_suite("transaction"))
{
    Fixture f;
    REQUIRE(f.transaction.start({{"init", "初始化"}, {"speech", "发送"}}, 20));
    f.clock.advance(20);
    REQUIRE((f.results.size() == 1 && !f.results.back().first && f.port->writes.size() == 1));
    f.port->feed("\x4f");
    f.port->reject_writes = true;
    REQUIRE(f.transaction.start({{"retry", "重试"}}));
    f.clock.advance(FrameGapMs);
    REQUIRE((f.results.size() == 2 && !f.results.back().first && !f.transaction.busy()));
    f.port->reject_writes = false;

    REQUIRE(f.transaction.start({{"speech", "播报", Reply::SpeechAcknowledgement, 250}, {"next", "后续命令"}}, 30));
    f.clock.advance(80);
    REQUIRE((f.transaction.busy() && f.waiting.back() == 250));
    f.port->feed("\x4f");
    f.clock.advance(FrameGapMs);
    REQUIRE(f.waiting.back() == 30);
    f.clock.advance(30);
    REQUIRE((f.results.size() == 3 && f.results.back().second.contains("后续命令超时")));
    REQUIRE(f.transaction.start({{"speech", "播报", Reply::SpeechAcknowledgement, 80}}));
    f.clock.advance(FrameGapMs + 80);
    REQUIRE((f.results.size() == 4 && f.results.back().second.contains("可能仍在合成")));
}

TEST_CASE("cancelled_ack_timer_and_queued_read_do_not_complete_replacement" * doctest::test_suite("transaction"))
{
    Fixture f;
    REQUIRE(f.transaction.start({{"old", "旧命令"}, {"must-not-send", "旧后续"}}));
    const auto old_handler = f.port->capture_handler();
    f.port->feed("\x4f");
    f.transaction.cancel();
    REQUIRE(f.transaction.start({{"new", "新命令"}}));
    f.clock.advance(34);
    REQUIRE(f.port->writes.size() == 1);
    f.clock.advance(1);
    REQUIRE((f.port->writes == std::vector<Bytes>{"old", "new"}));
    old_handler(ISerialTransport::Event::Readable);
    f.clock.advance(65);
    REQUIRE((f.transaction.busy() && f.results.size() == 1));
    f.port->close();
    REQUIRE((f.results.size() == 2 && !f.results.back().first && !f.transaction.busy()));
}

TEST_CASE("waiting_callback_can_cancel_and_restart" * doctest::test_suite("transaction"))
{
    Fixture f;
    f.on_wait = [&] {
        if (f.waiting.size() == 1) {
            f.transaction.cancel();
            REQUIRE(f.transaction.start({{"new", "new"}}));
        }
    };
    REQUIRE(f.transaction.start({{"old", "old"}, {"must-not-send", "tail"}}, 60));
    f.clock.advance(120);
    REQUIRE((f.port->writes == std::vector<Bytes>{"old", "new"}));
    REQUIRE((f.transaction.busy() && f.results.size() == 1 && !f.results[0].first));
    f.port->feed("\x4f");
    f.clock.advance(FrameGapMs);
    REQUIRE((f.results.size() == 2 && f.results.back().first && f.port->writes.size() == 2));
}

TEST_CASE("read_completed_before_write_submission_is_logged_without_acknowledging" * doctest::test_suite("transaction"))
{
    Fixture f;
    REQUIRE(f.transaction.start({{"first", "第一步"}, {"next", "第二步"}}));
    f.port->feed("\x4f");
    f.port->defer_write = true;
    f.clock.advance(FrameGapMs);
    REQUIRE((f.port->writes == std::vector<Bytes>{"first", "next"}));

    // The old overlapped read completes while the next write is queued.
    f.port->feed("\x4f");
    REQUIRE(f.log.entries().back().direction == FrameDirection::Rx);
    REQUIRE(f.log.entries().back().bytes == "\x4f");
    f.clock.advance(FrameGapMs);
    REQUIRE((f.results.empty() && f.transaction.busy()));

    // The worker can also submit the new write before the UI drains the old batch.
    f.port->buffer("\x4f");
    f.port->submit_write();
    f.port->capture_handler()(ISerialTransport::Event::Readable);
    f.clock.advance(FrameGapMs);
    REQUIRE((f.results.empty() && f.transaction.busy()));

    f.port->feed("\x4f");
    f.clock.advance(FrameGapMs);
    REQUIRE((f.results.size() == 1 && f.results.back().first));
}

TEST_CASE("progress_and_finish_callbacks_can_restart" * doctest::test_suite("transaction"))
{
    Fixture f;
    f.on_progress = [&](std::string_view label) {
        f.port->feed("\x4f");
        if (label == "old") {
            f.transaction.cancel();
            REQUIRE(f.transaction.start({{"new-frame", "new"}}));
        }
    };
    f.on_finish = [&](bool success) {
        if (success && f.port->writes.size() == 1)
            REQUIRE(f.transaction.start({{"from-finish", "finish"}}));
    };
    REQUIRE(f.transaction.start({{"old-frame", "old"}}));
    REQUIRE((f.port->writes == std::vector<Bytes>{"new-frame"}));
    f.clock.advance(60);
    REQUIRE((f.results.size() == 1 && !f.results[0].first));
    f.port->feed("\x4f");
    f.clock.advance(FrameGapMs);
    REQUIRE((f.port->writes == std::vector<Bytes>{"new-frame", "from-finish"}));
    f.port->feed("\x4f");
    f.clock.advance(FrameGapMs);
    REQUIRE((f.results.size() == 3 && f.results.back().first));
}

TEST_CASE("validates_every_frame_before_start_and_handles_transport_lifetime" * doctest::test_suite("transaction"))
{
    Fixture f;
    REQUIRE(!f.transaction.start({}));
    REQUIRE(!f.transaction.start({{"first", "first"}, {{}, "empty"}}));
    f.port->readable = false;
    REQUIRE(!f.transaction.start({{"valid", "valid"}}));
    f.port->readable = true;
    f.port->writable = false;
    REQUIRE(!f.transaction.start({{"valid", "valid"}}));
    f.port->writable = true;
    REQUIRE((f.port->writes.empty() && !f.transaction.busy() && f.results.empty()));
    REQUIRE(f.transaction.start({{"valid", "valid"}}));
    const auto posted = f.port->capture_handler();
    f.port.reset();
    REQUIRE((f.results.size() == 1 && !f.results[0].first));
    REQUIRE(!f.transaction.start({{"retry", "retry"}}));
    posted(ISerialTransport::Event::Readable);
    f.clock.advance(1100);
    REQUIRE(f.results.size() == 1);
    SerialTransaction missing(nullptr, f.clock);
    REQUIRE(!missing.start({{"valid", "valid"}}));
}

TEST_CASE("frame_log_capacity_and_clear" * doctest::test_suite("transaction"))
{
    FrameLog log(2);
    log.record(1, FrameDirection::Tx, "discard");
    log.record(2, FrameDirection::Rx, ByteView("\x00\xfe", 2));
    log.record(3, FrameDirection::Tx, "\x01");
    log.record(4, FrameDirection::Rx, {});
    REQUIRE(log.copy_text() == "2 ms RX 00 FE\n3 ms TX 01\n");
    log.clear();
    REQUIRE(log.entries().empty());
}

TEST_CASE("synchronous_callbacks_can_destroy_the_transaction" * doctest::test_suite("transaction"))
{
    test::FakeScheduler clock;
    auto port = std::make_shared<test::MemoryTransport>();
    REQUIRE(port->open());
    std::unique_ptr<SerialTransaction> transaction;
    SerialTransaction::Callbacks callbacks;
    std::size_t expected_writes = 1;
    SUBCASE("progress destroys before writing")
    {
        callbacks.progress = [&](std::string_view, std::size_t, std::size_t) { transaction.reset(); };
        expected_writes = 0;
    }
    SUBCASE("a synchronous transport callback destroys during write")
    {
        port->on_write = [&](ByteView) { transaction.reset(); };
    }
    SUBCASE("a synchronous acknowledgement destroys while consuming the reply")
    {
        port->on_write = [&](ByteView) { port->feed("\x4f"); };
        callbacks.module_response = [&](Milliseconds) { transaction.reset(); };
    }
    transaction = std::make_unique<SerialTransaction>(port, clock, nullptr, std::move(callbacks));
    REQUIRE(transaction->start({{"frame", "测试"}}));
    CHECK_FALSE(transaction);
    clock.advance(10000);
    CHECK(port->writes.size() == expected_writes);
    CHECK_FALSE(port->capture_handler());
}

TEST_CASE("frame_log_enforces_byte_budget_and_tracks_mutations" * doctest::test_suite("transaction"))
{
    FrameLog log(128, 5);
    const auto empty = log.revision();
    log.record(0, FrameDirection::Rx, {});
    REQUIRE(log.revision() == empty);
    log.record(1, FrameDirection::Tx, "12");
    const auto first = log.revision();
    log.record(2, FrameDirection::Rx, "3456");
    REQUIRE((first > empty && log.revision() > first));
    REQUIRE((log.entries().size() == 1 && log.entries().front().bytes == "3456"));
    log.record(3, FrameDirection::Rx, "ABCDEFG");
    REQUIRE((log.entries().size() == 1 && log.entries().front().bytes == "ABCDE"));
    const auto full = log.revision();
    log.clear();
    REQUIRE((log.entries().empty() && log.revision() > full));
    const auto cleared = log.revision();
    log.clear();
    REQUIRE(log.revision() == cleared);
}

TEST_CASE("real_time_gap_after_each_ack_including_final_ack" * doctest::test_suite("pacing"))
{
    test::RealScheduler clock;
    auto port = std::make_shared<test::MemoryTransport>();
    REQUIRE(port->open());
    bool finished = false;
    SerialTransaction transaction(port, clock, nullptr, {.finished = [&](bool success, std::string) {
        finished = success;
    }});
    REQUIRE(transaction.start({{"one", "one"}, {"two", "two"}}));
    auto acknowledged = clock.now_ms();
    port->feed("\x4f");
    REQUIRE(port->writes.size() == 1);
    REQUIRE(clock.run_next());
    REQUIRE(clock.now_ms() - acknowledged >= FrameGapMs);
    REQUIRE(port->writes.size() == 2);
    acknowledged = clock.now_ms();
    port->feed("\x4f");
    REQUIRE(!finished);
    REQUIRE(clock.run_next());
    REQUIRE((clock.now_ms() - acknowledged >= FrameGapMs && finished));
}
