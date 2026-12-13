#include "ydi_tts_protocol.h"

#undef NDEBUG
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>

static void check_tag(const uint8_t *tag, size_t size, const char *expected)
{
    assert(size == strlen(expected) && memcmp(tag, expected, size) == 0);
}

static void check_frames(void)
{
    const uint8_t gbk[] = {0xc4, 0xe3, 0xba, 0xc3}; /* GBK for the Chinese greeting. */
    const uint8_t speech[] = {0xfd, 0x00, 0x06, 0x01, 0x01, 0xc4, 0xe3, 0xba, 0xc3};
    const uint8_t status[] = {0xfd, 0x00, 0x01, 0x21};
    const uint8_t config[] = {0xfd, 0x00, 0x01, 0x05};
    const uint8_t maximum[YDI_MAX_TEXT_BYTES + 1] = {0};
    uint8_t frame[YDI_MAX_FRAME_BYTES];
    assert(sizeof ydi_status_query_frame == sizeof status &&
           memcmp(ydi_status_query_frame, status, sizeof status) == 0);
    assert(sizeof ydi_read_config_frame == sizeof config &&
           memcmp(ydi_read_config_frame, config, sizeof config) == 0);
    assert(ydi_text_frame(gbk, sizeof gbk, frame, sizeof frame) == sizeof speech);
    assert(memcmp(frame, speech, sizeof speech) == 0);
    printf("GBK speech frame:");
    for (size_t i = 0; i < sizeof speech; ++i)
        printf(" %02X", (unsigned)frame[i]);
    printf(" (%" PRIu32 " ms at speed 6)\n", ydi_speech_timeout_ms(sizeof gbk, 6));

    assert(ydi_text_frame(maximum, 1, frame, sizeof frame) == 6 && frame[2] == 3);
    assert(ydi_text_frame(maximum, YDI_MAX_TEXT_BYTES, frame, sizeof frame) == sizeof frame);
    assert(frame[1] == 1 && frame[2] == 0xf6);
    assert(ydi_text_frame(maximum, sizeof maximum, frame, sizeof frame) == 0);
    assert(ydi_text_frame(gbk, 0, frame, sizeof frame) == 0);
    assert(ydi_text_frame(gbk, sizeof gbk, frame, sizeof speech - 1) == 0);
    assert(ydi_text_frame(NULL, sizeof gbk, frame, sizeof frame) == 0);
    assert(ydi_text_frame(gbk, sizeof gbk, NULL, sizeof frame) == 0);
    assert(ydi_speech_timeout_ms(1, 7) == 3858);
    assert(ydi_speech_timeout_ms(501, 0) == UINT32_C(3003000));
    assert(ydi_speech_timeout_ms(-1, 31) == 3000);
}

static void check_commands(void)
{
    const char *const volumes[] = {"[v2]", "[v4]", "[v6]", "[v8]", "[v10]"};
    const char *const speeds[] = {"[s6]", "[s12]", "[s18]", "[s24]", "[s30]"};
    const char *const pitches[] = {"[t2]", "[t4]", "[t6]", "[t8]", "[t10]"};
    const char *const voices[] = {"[m3]", "[m51]", "[m52]", "[m53]", "[m54]", "[m55]", "[m56]", "[m57]"};
    uint8_t tag[11], frame[16];
    for (int i = 0; i < 5; ++i) {
        check_tag(tag, ydi_volume_command(i, tag, sizeof tag), volumes[i]);
        check_tag(tag, ydi_speed_command(i, tag, sizeof tag), speeds[i]);
        check_tag(tag, ydi_pitch_command(i, tag, sizeof tag), pitches[i]);
    }
    for (int i = 0; i < 8; ++i)
        check_tag(tag, ydi_voice_command(i, tag, sizeof tag), voices[i]);
    check_tag(tag, ydi_volume_command(-1, tag, sizeof tag), "[v2]");
    check_tag(tag, ydi_speed_command(5, tag, sizeof tag), "[s30]");
    assert(ydi_pitch_command(5, tag, sizeof tag) == 0);
    assert(ydi_voice_command(-1, tag, sizeof tag) == 0);
    assert(ydi_pitch_value_command(0, tag, sizeof tag) == 0);
    assert(ydi_voice_id_command(256, tag, sizeof tag) == 0);
    check_tag(tag, ydi_voice_id_command(0, tag, sizeof tag), "[m0]");
    check_tag(tag, ydi_sound_command(1, YDI_DEFAULT_VOICE_ID, tag, sizeof tag), "[t1][m56]");
    const size_t size = ydi_sound_command(10, 255, tag, sizeof tag);
    check_tag(tag, size, "[t10][m255]");
    assert(ydi_text_frame(tag, size, frame, sizeof frame) == sizeof frame);
    assert(frame[2] == 13 && memcmp(frame + 5, tag, size) == 0);
    assert(ydi_sound_command(11, 56, tag, sizeof tag) == 0);
    assert(ydi_sound_command(10, 255, tag, sizeof tag - 1) == 0);
    assert(ydi_tag(0x76, 2, NULL, sizeof tag) == 0);
    assert(ydi_sound_command(10, 255, NULL, sizeof tag) == 0);
    puts("Control tags and combined sound frame checked.");
}

static void check_stream(void)
{
    const uint8_t first[] = {0x00, 0x5e, 0x4f, 0x45};
    const uint8_t middle[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x5f, 0x45};
    const uint8_t tail[] = {0x4f, 30, 0, 1, 255, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x4f};
    const uint8_t valid[YDI_CONFIG_BYTES] = {0x5f, 0, 0, 30, 0, 1, 255};
    const uint8_t invalid[YDI_CONFIG_BYTES] = {0x5f, 0, 0, 31, 0, 1, 56};
    const uint8_t nak = YDI_NAK, ack = YDI_ACK;
    YdiConfiguration config = {0};
    YdiResponseParser parser;

    assert(!ydi_parse_configuration(NULL, sizeof valid, &config));
    assert(!ydi_parse_configuration(valid, sizeof valid, NULL));
    ydi_response_init(NULL, 0);
    assert(ydi_response_feed(NULL, &ack, 1) == YDI_PENDING);

    ydi_response_init(&parser, 0);
    assert(ydi_response_feed(&parser, first, sizeof first) == YDI_PENDING);
    assert(ydi_response_feed(&parser, NULL, 1) == YDI_PENDING);
    assert(ydi_response_feed(&parser, middle, sizeof middle) == YDI_PENDING);
    assert(ydi_response_feed(&parser, tail, sizeof tail - 1) == YDI_PENDING);
    assert(ydi_response_feed(&parser, tail + sizeof tail - 1, 1) == YDI_ACKNOWLEDGED);
    assert(ydi_response_feed(&parser, NULL, 1) == YDI_ACKNOWLEDGED);
    assert(ydi_response_feed(&parser, NULL, 0) == YDI_ACKNOWLEDGED);

    ydi_response_init(&parser, 1);
    assert(ydi_response_feed(&parser, &ack, 1) == YDI_PENDING);
    assert(ydi_response_feed(&parser, first, sizeof first) == YDI_PENDING);
    assert(ydi_response_feed(&parser, middle, sizeof middle) == YDI_PENDING);
    assert(ydi_response_feed(&parser, tail, sizeof tail) == YDI_CONFIGURATION);
    assert(parser.config.speed == 30 && parser.config.volume == 0 &&
           parser.config.pitch == 1 && parser.config.voice_id == 255);

    ydi_response_init(&parser, 1);
    assert(ydi_response_feed(&parser, &nak, 1) == YDI_REJECTED);
    ydi_response_init(&parser, 1);
    assert(ydi_response_feed(&parser, invalid, sizeof invalid) == YDI_INVALID_CONFIGURATION);
    puts("Fragmented status and configuration, ACK and NAK checked.");
}

int main(void)
{
    check_frames();
    check_commands();
    check_stream();
    puts("C protocol self-checks passed.");
    return 0;
}
