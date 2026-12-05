#include "platform_pixels.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
int main(void)
{
    const uint16_t colors[]={0xf800,0x07e0,0x001f,0xffff};
    uint16_t *pixels=malloc(480*480*2);
    assert(pixels);
    for (unsigned i=0;i<240*240;++i) pixels[i]=platform_swap16(colors[i%4]);
    platform_native_pixels(pixels,240);
    for (unsigned y=0;y<480;++y) for(unsigned x=0;x<480;++x)
        assert(pixels[y*480+x]==colors[((y/2)*240+x/2)%4]);
    for (unsigned i=0;i<480*480;++i) pixels[i]=platform_swap16(colors[i%4]);
    platform_native_pixels(pixels,480);
    for (unsigned i=0;i<480*480;++i) assert(pixels[i]==colors[i%4]);
    for (unsigned y=0;y<480;++y) for(unsigned x=0;x<480;++x) pixels[y*480+x]=(uint16_t)(y*480+x);
    platform_review_pixels(pixels);
    for (unsigned y=0;y<480;++y) for(unsigned x=0;x<480;++x) {
        uint16_t expected=0;
        if(y>=64 && y<384 && x>=80 && x<400)
            expected=(uint16_t)(((y-64)*480/320)*480+(x-80)*480/320);
        assert(pixels[y*480+x]==expected);
    }
    free(pixels);puts("RGB565: red/green/blue byte order and full 240-to-480 expansion passed");
    return 0;
}
