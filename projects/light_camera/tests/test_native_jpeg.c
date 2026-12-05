#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
int camera_native_jpeg(const uint16_t *,uint8_t **,size_t *);
int camera_native_decode(const uint8_t *,size_t,uint16_t *);
int main(void)
{
 uint16_t *pixels=malloc(480*480*2);assert(pixels);
 for(unsigned y=0;y<480;++y)for(unsigned x=0;x<480;++x)pixels[y*480+x]=y<240 ? 0xf800 : 0x001f;
 uint8_t *jpeg=NULL;size_t size=0;assert(camera_native_jpeg(pixels,&jpeg,&size)==0 && size>4);
 assert(camera_native_decode(jpeg,size,pixels)==0);
 uint16_t top=pixels[50*480+240],bottom=pixels[430*480+240];
 assert((top>>11)>28 && (top&31)<2 && (bottom&31)>28 && (bottom>>11)<2);
 free(jpeg);free(pixels);return 0;
}
