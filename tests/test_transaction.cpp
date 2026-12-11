#include "support/fake_scheduler.hpp"
#include "support/memory_transport.hpp"
#include "support/test.hpp"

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

    Fixture() { CHECK(port->open()); }
};

}

TEST(transaction, synchronous_ack_rejection_and_write_faults)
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
        CHECK(f.transaction.start({{"speech", "播报", Reply::SpeechAcknowledgement, 150}}));
        CHECK(f.waiting.empty());
        CHECK(f.results.size() == (row.success ? 0U : 1U));
        f.clock.advance(180);
        CHECK(f.results.size() == 1 && f.results.front().first == row.success);
        CHECK(!f.transaction.busy());
        if (row.accepted || row.write_error)
            CHECK(f.results.front().second.contains("写入失败"));
    }
}

TEST(transaction, fragmented_and_sticky_configuration_packets)
{
    auto reply = test::configuration_reply(8, 17, 9, 79);
    reply[10] = '\x45';
    reply[11] = '\x5f';
    const auto skipped = "\x5e" + Bytes(12, '\x4f');
    for (std::size_t split = 1; split < reply.size(); ++split) {
        Fixture f;
        CHECK(f.transaction.start({Read}));
        f.port->feed("\x41\x4f\x52\x54\x4e" + skipped.substr(0, 7));
        f.port->feed(skipped.substr(7) + reply.substr(0, split));
        CHECK(f.transaction.busy() && f.transaction.response().empty());
        f.port->feed(reply.substr(split) + reply + "\x4f");
        CHECK(f.transaction.response() == reply);
        f.clock.advance(34);
        CHECK(f.results.empty());
        f.clock.advance(1);
        CHECK(f.results.size() == 1 && f.results[0].first);
        CHECK(f.port->writes == std::vector<Bytes>{read_configuration_frame()});
    }
}

TEST(transaction, framing_prevents_payload_ack_and_reject)
{
    Fixture f;
    auto reply = test::configuration_reply(8, 17, 9, 79);
    reply[10] = '\x45';
    CHECK(f.transaction.start({{"set", "设置"}}));
    f.port->feed(reply.substr(0, 5));
    f.port->feed(reply.substr(5) + "\x5e" + Bytes(12, '\x4f'));
    f.clock.advance(50);
    CHECK(f.results.empty());
    f.port->feed("\x4f");
    f.clock.advance(FrameGapMs);
    CHECK(f.results.size() == 1 && f.results.back().first);

    CHECK(f.transaction.start({Read}, 30));
    f.port->feed("\x4f");
    f.port->feed(reply.substr(0, 10));
    f.clock.advance(30);
    CHECK(f.results.size() == 2 && !f.results.back().first && f.transaction.response().empty());
    CHECK(f.transaction.start({Read}));
    f.clock.advance(FrameGapMs);
    f.port->feed(test::configuration_reply(11, 5, 5, 3));
    CHECK(f.results.size() == 3 && !f.results.back().first && f.transaction.response().empty());
    CHECK(f.transaction.start({Read}));
    f.clock.advance(FrameGapMs);
    f.port->feed("\x45");
    CHECK(f.results.size() == 4 && !f.results.back().first);
    CHECK(f.results.back().second.contains("拒绝"));
}

TEST(transaction, sequence_discards_residual_bytes_and_logs_in_order)
{
    Fixture f;
    bool heartbeat = false;
    f.port->buffer("\x4f");
    CHECK(f.transaction.start({{"first", "one"}, {"second", "two"}}));
    CHECK(!f.transaction.start({{"overlap", "overlap"}}));
    CHECK(f.port->writes == std::vector<Bytes>{"first"});
    f.clock.schedule_after(0, [&] { heartbeat = true; });
    f.clock.advance(0);
    CHECK(heartbeat);
    f.port->feed("noise");
    f.port->feed("\x4f\x4f");
    f.port->buffer("\x4f");
    f.clock.advance(34);
    CHECK(f.port->writes.size() == 1);
    f.clock.advance(1);
    CHECK(f.port->writes == std::vector<Bytes>{"first", "second"});
    CHECK(f.results.empty());
    f.port->feed("\x4f");
    f.clock.advance(34);
    CHECK(f.results.empty());
    f.clock.advance(1);
    CHECK(f.results.size() == 1 && f.results[0].first && !f.transaction.busy());
    CHECK(f.log.entries().size() == 7);
    CHECK(f.log.entries()[0].direction == FrameDirection::Rx);
    CHECK(f.log.entries()[1].direction == FrameDirection::Tx);
    CHECK(f.log.entries()[1].hex() == "66 69 72 73 74");
    CHECK(f.log.entries()[5].timestamp_ms == 35);
    CHECK(f.log.copy_text().contains("35 ms RX 4F"));
}

TEST(transaction, timeout_overrides_and_failed_initialization_stop_the_sequence)
{
    Fixture f;
    CHECK(f.transaction.start({{"init", "初始化"}, {"speech", "发送"}}, 20));
    f.clock.advance(20);
    CHECK(f.results.size() == 1 && !f.results.back().first && f.port->writes.size() == 1);
    f.port->feed("\x4f");
    f.port->reject_writes = true;
    CHECK(f.transaction.start({{"retry", "重试"}}));
    f.clock.advance(FrameGapMs);
    CHECK(f.results.size() == 2 && !f.results.back().first && !f.transaction.busy());
    f.port->reject_writes = false;

    CHECK(f.transaction.start({{"speech", "播报", Reply::SpeechAcknowledgement, 250}, {"next", "后续命令"}}, 30));
    f.clock.advance(80);
    CHECK(f.transaction.busy() && f.waiting.back() == 250);
    f.port->feed("\x4f");
    f.clock.advance(FrameGapMs);
    CHECK(f.waiting.back() == 30);
    f.clock.advance(30);
    CHECK(f.results.size() == 3 && f.results.back().second.contains("后续命令超时"));
    CHECK(f.transaction.start({{"speech", "播报", Reply::SpeechAcknowledgement, 80}}));
    f.clock.advance(FrameGapMs + 80);
    CHECK(f.results.size() == 4 && f.results.back().second.contains("可能仍在合成"));
}

TEST(transaction, cancelled_ack_timer_and_queued_read_do_not_complete_replacement)
{
    Fixture f;
    CHECK(f.transaction.start({{"old", "旧命令"}, {"must-not-send", "旧后续"}}));
    const auto old_handler = f.port->capture_handler();
    f.port->feed("\x4f");
    f.transaction.cancel();
    CHECK(f.transaction.start({{"new", "新命令"}}));
    f.clock.advance(34);
    CHECK(f.port->writes.size() == 1);
    f.clock.advance(1);
    CHECK(f.port->writes == std::vector<Bytes>{"old", "new"});
    old_handler(ISerialTransport::Event::Readable);
    f.clock.advance(65);
    CHECK(f.transaction.busy() && f.results.size() == 1);
    f.port->close();
    CHECK(f.results.size() == 2 && !f.results.back().first && !f.transaction.busy());
}

TEST(transaction, waiting_callback_can_cancel_and_restart)
{
    Fixture f;
    f.on_wait = [&] {
        if (f.waiting.size() == 1) {
            f.transaction.cancel();
            CHECK(f.transaction.start({{"new", "new"}}));
        }
    };
    CHECK(f.transaction.start({{"old", "old"}, {"must-not-send", "tail"}}, 60));
    f.clock.advance(120);
    CHECK(f.port->writes == std::vector<Bytes>{"old", "new"});
    CHECK(f.transaction.busy() && f.results.size() == 1 && !f.results[0].first);
    f.port->feed("\x4f");
    f.clock.advance(FrameGapMs);
    CHECK(f.results.size() == 2 && f.results.back().first && f.port->writes.size() == 2);
}

TEST(transaction, read_completed_before_write_submission_is_logged_without_acknowledging)
{
    Fixture f;
    CHECK(f.transaction.start({{"first", "第一步"}, {"next", "第二步"}}));
    f.port->feed("\x4f");
    f.port->defer_write = true;
    f.clock.advance(FrameGapMs);
    CHECK(f.port->writes == std::vector<Bytes>{"first", "next"});

    // The old overlapped read completes while the next write is queued.
    f.port->feed("\x4f");
    CHECK(f.log.entries().back().direction == FrameDirection::Rx);
    CHECK(f.log.entries().back().bytes == "\x4f");
    f.clock.advance(FrameGapMs);
    CHECK(f.results.empty() && f.transaction.busy());

    // The worker can also submit the new write before the UI drains the old batch.
    f.port->buffer("\x4f");
    f.port->submit_write();
    f.port->capture_handler()(ISerialTransport::Event::Readable);
    f.clock.advance(FrameGapMs);
    CHECK(f.results.empty() && f.transaction.busy());

    f.port->feed("\x4f");
    f.clock.advance(FrameGapMs);
    CHECK(f.results.size() == 1 && f.results.back().first);
}

TEST(transaction, progress_and_finish_callbacks_can_restart)
{
    Fixture f;
    f.on_progress = [&](std::string_view label) {
        f.port->feed("\x4f");
        if (label == "old") {
            f.transaction.cancel();
            CHECK(f.transaction.start({{"new-frame", "new"}}));
        }
    };
    f.on_finish = [&](bool success) {
        if (success && f.port->writes.size() == 1)
            CHECK(f.transaction.start({{"from-finish", "finish"}}));
    };
    CHECK(f.transaction.start({{"old-frame", "old"}}));
    CHECK(f.port->writes == std::vector<Bytes>{"new-frame"});
    f.clock.advance(60);
    CHECK(f.results.size() == 1 && !f.results[0].first);
    f.port->feed("\x4f");
    f.clock.advance(FrameGapMs);
    CHECK(f.port->writes == std::vector<Bytes>{"new-frame", "from-finish"});
    f.port->feed("\x4f");
    f.clock.advance(FrameGapMs);
    CHECK(f.results.size() == 3 && f.results.back().first);
}

TEST(transaction, validates_every_frame_before_start_and_handles_transport_lifetime)
{
    Fixture f;
    CHECK(!f.transaction.start({}));
    CHECK(!f.transaction.start({{"first", "first"}, {{}, "empty"}}));
    f.port->readable = false;
    CHECK(!f.transaction.start({{"valid", "valid"}}));
    f.port->readable = true;
    f.port->writable = false;
    CHECK(!f.transaction.start({{"valid", "valid"}}));
    f.port->writable = true;
    CHECK(f.port->writes.empty() && !f.transaction.busy() && f.results.empty());
    CHECK(f.transaction.start({{"valid", "valid"}}));
    const auto posted = f.port->capture_handler();
    f.port.reset();
    CHECK(f.results.size() == 1 && !f.results[0].first);
    CHECK(!f.transaction.start({{"retry", "retry"}}));
    posted(ISerialTransport::Event::Readable);
    f.clock.advance(1100);
    CHECK(f.results.size() == 1);
    SerialTransaction missing(nullptr, f.clock);
    CHECK(!missing.start({{"valid", "valid"}}));
}

TEST(transaction, frame_log_capacity_and_clear)
{
    FrameLog log(2);
    log.record(1, FrameDirection::Tx, "discard");
    log.record(2, FrameDirection::Rx, ByteView("\x00\xfe", 2));
    log.record(3, FrameDirection::Tx, "\x01");
    log.record(4, FrameDirection::Rx, {});
    CHECK(log.copy_text() == "2 ms RX 00 FE\n3 ms TX 01\n");
    log.clear();
    CHECK(log.entries().empty());
}

TEST(transaction, frame_log_enforces_byte_budget_and_tracks_mutations)
{
    FrameLog log(128, 5);
    const auto empty = log.revision();
    log.record(0, FrameDirection::Rx, {});
    CHECK(log.revision() == empty);
    log.record(1, FrameDirection::Tx, "12");
    const auto first = log.revision();
    log.record(2, FrameDirection::Rx, "3456");
    CHECK(first > empty && log.revision() > first);
    CHECK(log.entries().size() == 1 && log.entries().front().bytes == "3456");
    log.record(3, FrameDirection::Rx, "ABCDEFG");
    CHECK(log.entries().size() == 1 && log.entries().front().bytes == "ABCDE");
    const auto full = log.revision();
    log.clear();
    CHECK(log.entries().empty() && log.revision() > full);
    const auto cleared = log.revision();
    log.clear();
    CHECK(log.revision() == cleared);
}

TEST(pacing, real_time_gap_after_each_ack_including_final_ack)
{
    test::RealScheduler clock;
    auto port = std::make_shared<test::MemoryTransport>();
    CHECK(port->open());
    bool finished = false;
    SerialTransaction transaction(port, clock, nullptr, {.finished = [&](bool success, std::string) {
        finished = success;
    }});
    CHECK(transaction.start({{"one", "one"}, {"two", "two"}}));
    auto acknowledged = clock.now_ms();
    port->feed("\x4f");
    CHECK(port->writes.size() == 1);
    CHECK(clock.run_next());
    CHECK(clock.now_ms() - acknowledged >= FrameGapMs);
    CHECK(port->writes.size() == 2);
    acknowledged = clock.now_ms();
    port->feed("\x4f");
    CHECK(!finished);
    CHECK(clock.run_next());
    CHECK(clock.now_ms() - acknowledged >= FrameGapMs && finished);
}
