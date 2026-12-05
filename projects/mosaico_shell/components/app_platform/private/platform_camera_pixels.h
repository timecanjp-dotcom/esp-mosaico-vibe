#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
enum { PHOTO_EDGE=480, PHOTO_BYTES=480*480*2 };
static inline unsigned photo_clip(int n) { return n<0 ? 0u : n>255 ? 255u : (unsigned)n; }
/* UYVY/BT.601 limited range, center square crop and nearest-neighbor resize.
 * The container alone rotates the panel/touch; no second board rotation here. */
static inline bool photo_convert_uyvy(const uint8_t *src,size_t bytes,unsigned w,
                                      unsigned h,unsigned stride,uint16_t *out)
{
    /* esp-video leaves packed UYVY stride unspecified; BSP examples use width * 2. */
    if (!stride && w<=UINT32_MAX/2) stride=w*2;
    if (!src || !out || w<2 || !h || (w&1) || w>UINT32_MAX/2 || stride<w*2
        || h>SIZE_MAX/stride || bytes<(size_t)stride*h) return false;
    unsigned edge=w<h ? w : h,ox=(w-edge)/2,oy=(h-edge)/2;
    for (unsigned y=0;y<PHOTO_EDGE;++y) {
        const uint8_t *row=src+(size_t)(oy+(uint64_t)y*edge/PHOTO_EDGE)*stride;
        for (unsigned x=0;x<PHOTO_EDGE;++x) {
            unsigned sx=ox+(unsigned)((uint64_t)x*edge/PHOTO_EDGE);
            const uint8_t *pair=row+(size_t)(sx&~1u)*2;
            int u=(int)pair[0]-128,v=(int)pair[2]-128;
            int l=(int)pair[(sx&1) ? 3 : 1]-16;if(l<0)l=0;
            unsigned red=photo_clip((298*l+409*v+128)>>8);
            unsigned green=photo_clip((298*l-100*u-208*v+128)>>8);
            unsigned blue=photo_clip((298*l+516*u+128)>>8);
            out[(size_t)y*PHOTO_EDGE+x]=(uint16_t)(((red>>3)<<11)|((green>>2)<<5)|(blue>>3));
        }
    }
    return true;
}
