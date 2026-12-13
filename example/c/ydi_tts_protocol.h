#ifndef YDI_TTS_PROTOCOL_H
#define YDI_TTS_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define YDI_BAUD_RATE UINT32_C(115200)

enum {
    YDI_DATA_BITS = 8,
    YDI_STOP_BITS = 1,
    YDI_FRAME_GAP_MS = 35,
    YDI_NORMAL_TIMEOUT_MS = 1000,
    YDI_CONFIG_TIMEOUT_MS = 2000,
    YDI_MAX_TEXT_BYTES = 500,
    YDI_MAX_FRAME_BYTES = YDI_MAX_TEXT_BYTES + 5,
    YDI_CONFIG_BYTES = 18,
    YDI_STATUS_BYTES = 13,
    YDI_ACK = 0x4f,
    YDI_NAK = 0x45,
    YDI_CONFIG_HEADER = 0x5f,
    YDI_STATUS_HEADER = 0x5e,
    YDI_DEFAULT_VOICE_ID = 56
};

static const uint8_t ydi_status_query_frame[] = {0xfd, 0x00, 0x01, 0x21};
static const uint8_t ydi_read_config_frame[] = {0xfd, 0x00, 0x01, 0x05};
static const int ydi_volume_values[] = {2, 4, 6, 8, 10};
static const int ydi_speed_values[] = {6, 12, 18, 24, 30};
static const int ydi_pitch_values[] = {2, 4, 6, 8, 10};
static const int ydi_voice_ids[] = {3, 51, 52, 53, 54, 55, 56, 57};

typedef struct {
    uint8_t volume, speed, pitch, voice_id;
} YdiConfiguration;

typedef enum {
    YDI_PENDING, YDI_ACKNOWLEDGED, YDI_REJECTED, YDI_CONFIGURATION, YDI_INVALID_CONFIGURATION
} YdiReply;

typedef struct {
    uint8_t packet[YDI_CONFIG_BYTES];
    size_t used;
    int expect_config;
    YdiReply reply;
    YdiConfiguration config;
} YdiResponseParser;

/* Returns the frame size, or 0 for invalid length or insufficient output space. */
static inline size_t ydi_text_frame(const uint8_t *payload, size_t size,
                                    uint8_t *frame, size_t capacity)
{
    size_t length;
    if (!payload || !frame || size == 0 || size > YDI_MAX_TEXT_BYTES || capacity < size + 5)
        return 0;
    length = size + 2;
    memmove(frame + 5, payload, size);
    frame[0] = 0xfd;
    frame[1] = (uint8_t)(length >> 8);
    frame[2] = (uint8_t)(length & 0xff);
    frame[3] = 0x01;
    frame[4] = 0x01;
    return size + 5;
}

static inline uint32_t ydi_speech_timeout_ms(int32_t bytes, int speed)
{
    const int32_t count = bytes < 0 ? 0 : (bytes > YDI_MAX_TEXT_BYTES ? YDI_MAX_TEXT_BYTES : bytes);
    const int rate = speed < 1 ? 1 : (speed > 30 ? 30 : speed);
    return UINT32_C(3000) + ((uint32_t)count * UINT32_C(6000) + (uint32_t)rate - 1) / (uint32_t)rate;
}

/* Tag builders return the payload length. Output is ASCII without a trailing NUL. */
static inline size_t ydi_tag(uint8_t tag, int value, uint8_t *out, size_t capacity)
{
    size_t digits;
    if (!out || value < 0 || value > 255)
        return 0;
    digits = value >= 100 ? 3u : (value >= 10 ? 2u : 1u);
    if (capacity < digits + 3)
        return 0;
    out[0] = 0x5b;
    out[1] = tag;
    out[digits + 2] = 0x5d;
    for (size_t i = digits + 1; i >= 2; --i) {
        out[i] = (uint8_t)(0x30 + value % 10);
        value /= 10;
    }
    return digits + 3;
}

static inline size_t ydi_volume_command(int level, uint8_t *out, size_t capacity)
{
    const int index = level < 0 ? 0 : (level > 4 ? 4 : level);
    return ydi_tag(0x76, ydi_volume_values[index], out, capacity);
}

static inline size_t ydi_speed_command(int level, uint8_t *out, size_t capacity)
{
    const int index = level < 0 ? 0 : (level > 4 ? 4 : level);
    return ydi_tag(0x73, ydi_speed_values[index], out, capacity);
}

static inline size_t ydi_pitch_value_command(int pitch, uint8_t *out, size_t capacity)
{
    return pitch >= 1 && pitch <= 10 ? ydi_tag(0x74, pitch, out, capacity) : 0;
}

static inline size_t ydi_pitch_command(int level, uint8_t *out, size_t capacity)
{
    return level >= 0 && level < 5 ? ydi_pitch_value_command(ydi_pitch_values[level], out, capacity) : 0;
}

static inline size_t ydi_voice_id_command(int voice_id, uint8_t *out, size_t capacity)
{
    return ydi_tag(0x6d, voice_id, out, capacity);
}

static inline size_t ydi_voice_command(int index, uint8_t *out, size_t capacity)
{
    return index >= 0 && index < 8 ? ydi_voice_id_command(ydi_voice_ids[index], out, capacity) : 0;
}

static inline size_t ydi_sound_command(int pitch, int voice_id, uint8_t *out, size_t capacity)
{
    if (!out)
        return 0;
    uint8_t tags[11];
    const size_t pitch_size = ydi_pitch_value_command(pitch, tags, sizeof tags);
    const size_t voice_size = ydi_voice_id_command(voice_id, tags + pitch_size, sizeof tags - pitch_size);
    const size_t size = pitch_size + voice_size;
    if (pitch_size == 0 || voice_size == 0 || capacity < size)
        return 0;
    memcpy(out, tags, size);
    return size;
}

static inline int ydi_parse_configuration(const uint8_t *reply, size_t size, YdiConfiguration *config)
{
    if (!reply || !config || size != YDI_CONFIG_BYTES || reply[0] != YDI_CONFIG_HEADER ||
        reply[3] < 1 || reply[3] > 30 || reply[4] > 10 || reply[5] < 1 || reply[5] > 10)
        return 0;
    *config = (YdiConfiguration){reply[4], reply[3], reply[5], reply[6]};
    return 1;
}

static inline void ydi_response_init(YdiResponseParser *parser, int expect_config)
{
    if (!parser)
        return;
    *parser = (YdiResponseParser){0};
    parser->expect_config = expect_config;
}

/* Feed each received chunk until a reply completes. Reinitialize before the next request. */
static inline YdiReply ydi_response_feed(YdiResponseParser *parser, const uint8_t *chunk, size_t size)
{
    if (!parser)
        return YDI_PENDING;
    if (size > 0 && !chunk)
        return parser->reply;
    for (size_t i = 0; i < size && parser->reply == YDI_PENDING; ++i) {
        const uint8_t code = chunk[i];
        if (parser->used != 0 || code == YDI_CONFIG_HEADER || code == YDI_STATUS_HEADER) {
            parser->packet[parser->used++] = code;
            const int is_config = parser->packet[0] == YDI_CONFIG_HEADER;
            const size_t packet_size = is_config ? YDI_CONFIG_BYTES : YDI_STATUS_BYTES;
            if (parser->used == packet_size) {
                parser->used = 0;
                if (is_config && parser->expect_config) {
                    parser->reply = ydi_parse_configuration(parser->packet, packet_size, &parser->config)
                        ? YDI_CONFIGURATION : YDI_INVALID_CONFIGURATION;
                }
            }
        } else if (code == YDI_NAK) {
            parser->reply = YDI_REJECTED;
        } else if (code == YDI_ACK && !parser->expect_config) {
            parser->reply = YDI_ACKNOWLEDGED;
        }
    }
    return parser->reply;
}

#endif
