#include "support/device_reply.hpp"

#include <doctest/doctest.h>

#include <limits>

using namespace ydi;

TEST_CASE("golden_frames_and_length_boundaries" * doctest::test_suite("protocol"))
{
    REQUIRE(status_query_frame() == Bytes("\xfd\x00\x01\x21", 4));
    REQUIRE(read_configuration_frame() == Bytes("\xfd\x00\x01\x05", 4));
    REQUIRE(text_frame("[t9]") == Bytes("\xfd\x00\x06\x01\x01[t9]", 9));
    REQUIRE(text_frame("[m56]") == Bytes("\xfd\x00\x07\x01\x01[m56]", 10));
    REQUIRE(text_frame(voice_command(1)) == Bytes("\xfd\x00\x07\x01\x01[m51]", 10));
    REQUIRE(text_frame(pitch_command(4)) == Bytes("\xfd\x00\x07\x01\x01[t10]", 10));
    for (const auto size : {1U, 253U, 254U, 500U}) {
        const Bytes payload(size, 'a');
        const auto frame = text_frame(payload);
        REQUIRE(frame.size() == size + 5);
        REQUIRE(static_cast<unsigned char>(frame[0]) == 0xfd);
        REQUIRE(((static_cast<unsigned int>(static_cast<unsigned char>(frame[1])) << 8)
               | static_cast<unsigned char>(frame[2])) == size + 2);
        REQUIRE(frame.substr(3, 2) == "\x01\x01");
        REQUIRE(frame.substr(5) == payload);
    }
    REQUIRE(text_frame(Bytes(501, 'x')).empty());
    REQUIRE(text_frame({}).empty());
}

TEST_CASE("cp936_rejects_invalid_input_and_retains_over_limit_count" * doctest::test_suite("protocol"))
{
    const auto mixed = encode_text("中文ABC");
    REQUIRE(mixed.valid());
    REQUIRE(mixed.bytes == "\xd6\xd0\xce\xc4" "ABC");
    REQUIRE(encode_text("🙂").error == TextError::Unsupported);
    REQUIRE(encode_text(u"🙂").error == TextError::Unsupported);
    for (const auto invalid : {"\xed\xa0\x80", "\xed\xb0\x80", "\xc0\xaf", "\xf4\x90\x80\x80",
                               "\xe4\xb8", "\x80", "\xe4\x41\xad"})
        REQUIRE(encode_text(invalid).error == TextError::Unsupported);
    REQUIRE(encode_text(std::u16string(1, 0xd800)).error == TextError::Unsupported);
    REQUIRE(encode_text(std::u16string(1, 0xdc00)).error == TextError::Unsupported);
    REQUIRE(encode_text(std::string_view{}).error == TextError::Empty);
    REQUIRE(encode_text(" \n\t　").error == TextError::Empty);
    REQUIRE(encode_text(" 中 ").bytes == " \xd6\xd0 ");
    REQUIRE(encode_text(std::u16string(250, u'中')).bytes.size() == 500);
    REQUIRE(encode_text(std::u16string(250, u'中')).valid());
    const auto long_cjk = encode_text(std::u16string(251, u'中'));
    REQUIRE(long_cjk.error == TextError::TooLong);
    REQUIRE(long_cjk.bytes.size() == 502);
    REQUIRE(encode_text(Bytes(501, 'x')).bytes.size() == 501);
}

TEST_CASE("oversized input is bounded before GBK conversion" * doctest::test_suite("protocol"))
{
    const auto cjk = encode_text(std::u16string(1000, u'中'));
    REQUIRE(cjk.error == TextError::TooLong);
    CHECK(cjk.bytes.size() == 2000);
    const auto boundary = encode_text(std::u16string(8192, u'中'));
    REQUIRE(boundary.error == TextError::TooLong);
    CHECK(boundary.bytes.size() == 16384);
    for (const auto& result : {encode_text(std::u16string(8193, u' ')),
                               encode_text(Bytes(8193, 'x')),
                               encode_text(Bytes(32769, '\xff'))}) {
        CHECK(result.error == TextError::TooLong);
        CHECK(result.bytes.empty());
    }
}

TEST_CASE("parameter_commands_and_labels" * doctest::test_suite("protocol"))
{
    constexpr std::array voices{"[m3]", "[m51]", "[m52]", "[m53]", "[m54]", "[m55]", "[m56]", "[m57]"};
    constexpr std::array labels{"音色 01 · 女声", "音色 02 · 男声", "音色 03 · 男声", "音色 04 · 女声",
                                "音色 05 · 特殊音色", "音色 06 · 女童声", "音色 07 · 男童声", "音色 08 · 男童声"};
    for (int index = 0; index < static_cast<int>(voices.size()); ++index) {
        REQUIRE(voice_command(index) == voices[static_cast<std::size_t>(index)]);
        REQUIRE(voice_label(index) == labels[static_cast<std::size_t>(index)]);
        REQUIRE(voice_id_label(VoiceIds[static_cast<std::size_t>(index)]) == voice_label(index));
    }
    for (int level = 0; level < 5; ++level) {
        REQUIRE(volume_command(level) == "[v" + std::to_string((level + 1) * 2) + "]");
        REQUIRE(speed_command(level) == "[s" + std::to_string((level + 1) * 6) + "]");
        REQUIRE(pitch_command(level) == "[t" + std::to_string((level + 1) * 2) + "]");
    }
    REQUIRE((voice_command(-1).empty() && voice_command(8).empty()));
    REQUIRE((voice_label(-1).empty() && voice_label(8).empty()));
    REQUIRE((pitch_command(-1).empty() && pitch_command(5).empty()));
    REQUIRE((pitch_value_command(0).empty() && pitch_value_command(11).empty()));
    REQUIRE((voice_id_command(-1).empty() && voice_id_command(256).empty()));
    REQUIRE(pitch_value_command(9) == "[t9]");
    REQUIRE(voice_id_command(79) == "[m79]");
    REQUIRE(voice_id_label(79) == "模块音色 · ID 79");
    REQUIRE((volume_command(-1) == "[v2]" && volume_command(99) == "[v10]"));
    REQUIRE((speed_command(-1) == "[s6]" && speed_command(99) == "[s30]"));
}

TEST_CASE("configuration_schema_and_level_mapping" * doctest::test_suite("protocol"))
{
    const auto documented = test::configuration_reply(8, 5, 5, 3);
    REQUIRE(parse_configuration(documented) == Configuration{8, 5, 5, 3});
    REQUIRE(!parse_configuration(documented.substr(0, 17)));
    REQUIRE(!parse_configuration(documented + '\0'));
    REQUIRE(!parse_configuration("!" + documented.substr(1)));
    for (const auto invalid : {Configuration{11, 5, 5, 3}, {8, 0, 5, 3}, {8, 31, 5, 3},
                               {8, 5, 0, 3}, {8, 5, 11, 3}})
        REQUIRE(!parse_configuration(test::configuration_reply(invalid.volume, invalid.speed, invalid.pitch, invalid.voice_id)));
    REQUIRE(parse_configuration(test::configuration_reply(0, 1, 1, 79)) == Configuration{0, 1, 1, 79});
    REQUIRE(parse_configuration(test::configuration_reply(10, 30, 10, 255)) == Configuration{10, 30, 10, 255});
    REQUIRE(nearest_level(0, VolumeValues) == 0);
    REQUIRE(nearest_level(3, VolumeValues) == 0);
    REQUIRE(nearest_level(8, VolumeValues) == 3);
    REQUIRE(nearest_level(17, SpeedValues) == 2);
    REQUIRE(nearest_level(30, SpeedValues) == 4);
    REQUIRE(nearest_level(9, PitchValues) == 3);
    REQUIRE(nearest_level(3, PitchValues) == 0);
    REQUIRE(nearest_level(std::numeric_limits<int>::min(), PitchValues) == 0);
    REQUIRE(nearest_level(std::numeric_limits<int>::max(), PitchValues) == 4);
}

TEST_CASE("speech_budget_ceiling_and_clamps" * doctest::test_suite("protocol"))
{
    REQUIRE(speech_timeout_ms(40, 6) == 43000);
    REQUIRE(speech_timeout_ms(40, 30) == 11000);
    REQUIRE(speech_timeout_ms(500, 6) == 503000);
    REQUIRE(speech_timeout_ms(500, 1) == 3003000);
    REQUIRE(speech_timeout_ms(40, 17) == 17118);
    REQUIRE(speech_timeout_ms(-1, 6) == 3000);
    REQUIRE(speech_timeout_ms(40, 99) == 11000);
    REQUIRE(speech_timeout_ms(std::numeric_limits<std::ptrdiff_t>::max(), 0) == 3003000);
    for (int speed = 1; speed <= 30; ++speed) {
        REQUIRE(speech_timeout_ms(500, speed) > speech_timeout_ms(40, speed));
        if (speed > 1)
            REQUIRE(speech_timeout_ms(40, speed) < speech_timeout_ms(40, speed - 1));
    }
}
