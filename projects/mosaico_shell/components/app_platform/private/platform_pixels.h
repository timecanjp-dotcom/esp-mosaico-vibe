#pragma once
#include <stdint.h>
#include <string.h>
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

/* Shrink forward, relocate backwards: no second full-frame allocation is needed. */
static inline void platform_review_pixels(uint16_t *pixels)
{
    enum { EDGE=320, LEFT=80, TOP=64, SCREEN=480 };
    for (unsigned y=0;y<EDGE;++y) for (unsigned x=0;x<EDGE;++x)
        pixels[y*EDGE+x]=pixels[(y*SCREEN/EDGE)*SCREEN+x*SCREEN/EDGE];
    for (int y=EDGE-1;y>=0;--y)
        memmove(pixels+(TOP+(unsigned)y)*SCREEN+LEFT,pixels+(unsigned)y*EDGE,EDGE*2);
    memset(pixels,0,TOP*SCREEN*2);
    memset(pixels+(TOP+EDGE)*SCREEN,0,(SCREEN-TOP-EDGE)*SCREEN*2);
    for (unsigned y=TOP;y<TOP+EDGE;++y) {
        memset(pixels+y*SCREEN,0,LEFT*2);
        memset(pixels+y*SCREEN+LEFT+EDGE,0,LEFT*2);
    }
}
