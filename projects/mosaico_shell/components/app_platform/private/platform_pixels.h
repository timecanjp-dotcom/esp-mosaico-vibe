#pragma once
#include <stdint.h>
/* JPEG RGB order is big endian. Canvas is native little-endian RGB565.
 * Caller supplies one full 480-square allocation; edge is validated 240/480. */
static inline uint16_t platform_swap16(uint16_t v) { return (uint16_t)((v>>8)|(v<<8)); }
static inline void platform_native_pixels(uint16_t *pixels,unsigned edge)
{
    if (edge==480) {
        for (unsigned i=0;i<480*480;++i) pixels[i]=platform_swap16(pixels[i]);
        return;
    }
    for (int y=239;y>=0;--y) for (int x=239;x>=0;--x) {
        uint16_t value=platform_swap16(pixels[y*240+x]);
        unsigned destination=(unsigned)y*2*480+(unsigned)x*2;
        pixels[destination]=pixels[destination+1]=value;
        pixels[destination+480]=pixels[destination+481]=value;
    }
}
