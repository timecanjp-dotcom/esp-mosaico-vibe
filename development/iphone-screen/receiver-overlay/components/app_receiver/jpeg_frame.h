#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Header-only validation has no IDF dependencies and is exercised on the host.
 * Reject progressive/other SOF types before submitting to the JPEG peripheral.
 * This is a bounded preflight, not a replacement for the decoder's validation. */
static inline bool jpeg_frame_valid(const uint8_t *bytes, size_t length)
{
    if (!bytes || length < 4 || length > 262144 || bytes[0] != 0xff || bytes[1] != 0xd8 ||
        bytes[length - 2] != 0xff || bytes[length - 1] != 0xd9) return false;
    size_t offset = 2;
    bool baseline = false;
    while (offset < length) {
        if (bytes[offset++] != 0xff) return false;
        while (offset < length && bytes[offset] == 0xff) offset++;
        if (offset >= length) return false;
        const uint8_t marker = bytes[offset++];
        if (marker == 0xda) return baseline; /* Entropy stream belongs to decoder. */
        if (marker == 0 || marker == 0xd8 || marker == 0xd9 ||
            (marker >= 0xd0 && marker <= 0xd7)) return false;
        if (offset + 2 > length) return false;
        const size_t segment = ((size_t)bytes[offset] << 8) | bytes[offset + 1];
        if (segment < 2 || segment > length - offset) return false;
        if (marker >= 0xc0 && marker <= 0xcf && marker != 0xc4 &&
            marker != 0xc8 && marker != 0xcc) {
            if (marker != 0xc0 || baseline || segment < 8) return false;
            const unsigned height = ((unsigned)bytes[offset + 3] << 8) | bytes[offset + 4];
            const unsigned width = ((unsigned)bytes[offset + 5] << 8) | bytes[offset + 6];
            const unsigned components = bytes[offset + 7];
            if (bytes[offset + 2] != 8 || height != width || (width != 240 && width != 480) ||
                components != 3 || segment != 8 + components * 3) return false;
            baseline = true;
        }
        offset += segment;
    }
    return false;
}
