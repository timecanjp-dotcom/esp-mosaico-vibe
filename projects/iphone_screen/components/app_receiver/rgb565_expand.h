#pragma once
#include <stdint.h>
#include <string.h>
/* Caller owns 4 * edge * edge pixels. Input occupies the first edge*edge.
 * Reverse traversal permits exact 2x nearest-neighbor expansion in place.
 * Pixel values are opaque: wire byte order is preserved. */
static inline void rgb565_expand2x(uint16_t *pixels, unsigned edge)
{
    unsigned width = edge * 2;
    for (int y = (int)edge - 1; y >= 0; --y) {
        uint16_t *row = pixels + (unsigned)y * 2 * width;
        for (int x = (int)edge - 1; x >= 0; --x) {
            uint16_t pixel = pixels[(unsigned)y * edge + (unsigned)x];
            row[x * 2] = row[x * 2 + 1] = pixel;
        }
        memcpy(row + width, row, width * sizeof(*row));
    }
}
