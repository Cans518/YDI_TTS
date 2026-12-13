#include "ydi_tts_protocol.hpp"

#undef NDEBUG
#include <cassert>
#include <iomanip>
#include <iostream>

using namespace ydi;

// A transport calls on_read once per received chunk. The demo supplies a memory transport.
template<class Exchange>
ResponseParser request(Exchange&& exchange, const Bytes& frame, ExpectedReply expected, std::int32_t timeout_ms)
{
    ResponseParser parser(expected);
    exchange(frame, timeout_ms, [&parser](const Bytes& chunk) { return parser.feed(chunk); });
    return parser;
}

int main()
{
    const Bytes gbk{0xc4, 0xe3, 0xba, 0xc3}; // GBK for the Chinese greeting.
    const Bytes speech = text_frame(gbk);
    assert((speech == Bytes{0xfd, 0x00, 0x06, 0x01, 0x01, 0xc4, 0xe3, 0xba, 0xc3}));
    assert((status_query_frame() == Bytes{0xfd, 0x00, 0x01, 0x21}));
    assert((read_config_frame() == Bytes{0xfd, 0x00, 0x01, 0x05}));
    assert(text_frame({}).empty() && text_frame(Bytes(501)).empty());
    const auto maximum = text_frame(Bytes(500));
    assert(maximum.size() == 505 && maximum[1] == 1 && maximum[2] == 0xf6);
    assert(speech_timeout_ms(1, 7) == 3858 && speech_timeout_ms(501, 0) == 3003000);

    const auto check_tag = [](const Bytes& tag, const std::string& expected) {
        assert(std::string(tag.begin(), tag.end()) == expected);
    };
    const std::array volumes{"[v2]", "[v4]", "[v6]", "[v8]", "[v10]"};
    const std::array speeds{"[s6]", "[s12]", "[s18]", "[s24]", "[s30]"};
    const std::array pitches{"[t2]", "[t4]", "[t6]", "[t8]", "[t10]"};
    const std::array voices{"[m3]", "[m51]", "[m52]", "[m53]", "[m54]", "[m55]", "[m56]", "[m57]"};
    for (std::size_t i = 0; i < volumes.size(); ++i) {
        check_tag(volume_command(static_cast<int>(i)), volumes[i]);
        check_tag(speed_command(static_cast<int>(i)), speeds[i]);
        check_tag(pitch_command(static_cast<int>(i)), pitches[i]);
    }
    for (std::size_t i = 0; i < voices.size(); ++i)
        check_tag(voice_command(static_cast<int>(i)), voices[i]);
    check_tag(volume_command(-1), "[v2]");
    check_tag(speed_command(5), "[s30]");
    check_tag(voice_id_command(0), "[m0]");
    check_tag(sound_command(9, default_voice_id), "[t9][m56]");
    check_tag(sound_command(10, 255), "[t10][m255]");
    assert(pitch_command(-1).empty() && voice_command(8).empty());
    assert(sound_command(0, 56).empty() && sound_command(10, 256).empty());
    const Bytes sound = text_frame(sound_command(10, 255));
    assert(sound.size() == 16 && sound[2] == 13);

    std::int32_t clock_ms = 0;
    std::int32_t next_write_ms = 0;
    const auto loopback = [&](const Bytes& sent, std::int32_t timeout_ms, const auto& on_read) {
        // Advance the simulated clock to the next permitted write time.
        clock_ms = std::max(clock_ms, next_write_ms);
        const bool read_config = sent == read_config_frame();
        const auto expected_timeout = read_config ? config_timeout_ms :
            (sent == speech ? speech_timeout_ms(4, 6) : normal_timeout_ms);
        assert(timeout_ms == expected_timeout);
        std::cout << "TX at " << clock_ms << " ms:" << std::hex << std::setfill('0');
        for (const auto byte : sent)
            std::cout << ' ' << std::setw(2) << static_cast<unsigned>(byte);
        std::cout << std::dec << " (timeout " << timeout_ms << " ms)\n";

        if (read_config)
            assert(on_read({ack}) == Reply::Pending);
        assert(on_read({0, status_header, ack, nak}) == Reply::Pending);
        assert(on_read({0, 0, 0, 0, 0, 0, 0, 0, 0, 0, config_header, nak}) == Reply::Pending);
        const auto parsed = on_read({ack, 6, 2, 9, 56, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
        assert(parsed == (read_config ? Reply::Configuration : Reply::Pending));
        if (!read_config)
            on_read({ack});
        ++clock_ms; // Simulated receive time for the successful reply.
        next_write_ms = clock_ms + frame_gap_ms;
    };

    assert(request(loopback, status_query_frame(), ExpectedReply::Acknowledgement, normal_timeout_ms).reply() ==
           Reply::Acknowledged);
    assert(request(loopback, sound, ExpectedReply::Acknowledgement, normal_timeout_ms).reply() ==
           Reply::Acknowledged);
    const auto reply = request(loopback, read_config_frame(), ExpectedReply::Configuration, config_timeout_ms);
    const auto& config = reply.configuration();
    assert(config && config->speed == 6 && config->volume == 2 && config->pitch == 9 && config->voice_id == 56);
    std::cout << "RX configuration, voice ID " << config->voice_id << '\n';
    assert(request(loopback, speech, ExpectedReply::Acknowledgement, speech_timeout_ms(4, config->speed)).reply() ==
           Reply::Acknowledged);
    assert(clock_ms == 3 * (frame_gap_ms + 1) + 1);

    ResponseParser rejected(ExpectedReply::Configuration);
    assert(rejected.feed({nak}) == Reply::Rejected);
    assert(parse_configuration(nullptr, config_bytes) == std::nullopt);
    ResponseParser invalid(ExpectedReply::Configuration);
    Bytes packet(config_bytes);
    packet[0] = config_header;
    assert(invalid.feed(packet) == Reply::InvalidConfiguration);
    std::cout << "C++ protocol and loopback self-checks passed.\n";
}
