#pragma once

#include <stddef.h>
#include <stdint.h>

enum { RECORDER_SUBTITLE_BYTES = 65536, RECORDER_CAPTION_BYTES = 240 };

/* MSC1 followed by ordered records with little-endian start/end milliseconds
 * (u32), UTF-8 byte count (u16), and the text bytes. */
int recorder_subtitles_validate(const uint8_t *, size_t, uint32_t duration_ms);
size_t recorder_subtitles_at(const uint8_t *, size_t, uint32_t position_ms,
                             char output[RECORDER_CAPTION_BYTES + 1]);
