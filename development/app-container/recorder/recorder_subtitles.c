#include "recorder_subtitles.h"
#include <string.h>

enum { MAGIC_BYTES = 4, RECORD_HEADER_BYTES = 10 };

static uint32_t le32(const uint8_t *data)
{
    return (uint32_t)data[0] | (uint32_t)data[1] << 8
        | (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

static size_t length(const uint8_t *data)
{
    return (size_t)data[8] | (size_t)data[9] << 8;
}

static int valid_text(const uint8_t *text, size_t size)
{
    for (size_t i = 0; i < size;) {
        unsigned code = text[i++];
        if (code == '\n' || (code >= 32 && code <= 126)) {
            continue;
        }
        if (code < 0xc2 || code > 0xf4) {
            return 0;
        }
        unsigned remaining = code <= 0xdf ? 1 : code <= 0xef ? 2 : 3;
        if (i + remaining > size
            || (code == 0xe0 && text[i] < 0xa0) || (code == 0xed && text[i] >= 0xa0)
            || (code == 0xf0 && text[i] < 0x90) || (code == 0xf4 && text[i] > 0x8f)) {
            return 0;
        }
        while (remaining--) {
            if ((text[i++] & 0xc0u) != 0x80u) {
                return 0;
            }
        }
    }
    return 1;
}

int recorder_subtitles_validate(const uint8_t *data, size_t size, uint32_t duration_ms)
{
    if (!data || size <= MAGIC_BYTES || size > RECORDER_SUBTITLE_BYTES || memcmp(data, "MSC1", MAGIC_BYTES)) {
        return 0;
    }
    uint32_t previous = 0;
    for (size_t i = MAGIC_BYTES; i < size;) {
        if (size - i < RECORD_HEADER_BYTES) {
            return 0;
        }
        size_t text_bytes = length(data + i);
        uint32_t start = le32(data + i);
        uint32_t end = le32(data + i + 4);
        i += RECORD_HEADER_BYTES;
        if (!text_bytes || text_bytes > RECORDER_CAPTION_BYTES || text_bytes > size - i
            || start < previous || end <= start || end > duration_ms
            || !valid_text(data + i, text_bytes)) {
            return 0;
        }
        previous = start;
        i += text_bytes;
    }
    return 1;
}

size_t recorder_subtitles_at(const uint8_t *data, size_t size, uint32_t ms,
                             char output[RECORDER_CAPTION_BYTES + 1])
{
    output[0] = 0;
    size_t matched = 0;
    if (!data) {
        return 0;
    }
    for (size_t i = MAGIC_BYTES; i < size && size - i >= RECORD_HEADER_BYTES;) {
        uint32_t start = le32(data + i);
        uint32_t end = le32(data + i + 4);
        size_t bytes = length(data + i);
        size_t text = i + RECORD_HEADER_BYTES;
        if (bytes > size - text || bytes > RECORDER_CAPTION_BYTES || start > ms) {
            break;
        }
        if (ms < end) {
            memcpy(output, data + text, bytes);
            output[bytes] = 0;
            matched = text;
        }
        i = text + bytes;
    }
    return matched;
}
