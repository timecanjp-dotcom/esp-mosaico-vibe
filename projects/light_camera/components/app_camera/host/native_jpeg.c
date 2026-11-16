#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include <CoreFoundation/CoreFoundation.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
/* Desktop adapter only. The exact filtered RGB565 frame is encoded, with no
 * dependency on a camera or shell screenshot. malloc is per photo, not preview. */
int camera_native_jpeg(const uint16_t *pixels,uint8_t **out,size_t *size)
{
    const size_t edge=480;
    uint8_t *rgb=malloc(edge*edge*3);if(!rgb)return -1;
    for(size_t i=0;i<edge*edge;++i) {
        rgb[i*3]=(uint8_t)((pixels[i]>>11)*255/31);
        rgb[i*3+1]=(uint8_t)(((pixels[i]>>5)&63)*255/63);
        rgb[i*3+2]=(uint8_t)((pixels[i]&31)*255/31);
    }
    CGColorSpaceRef space=CGColorSpaceCreateDeviceRGB();
    CGDataProviderRef provider=CGDataProviderCreateWithData(NULL,rgb,edge*edge*3,NULL);
    CGImageRef image=NULL;CFMutableDataRef data=NULL;CGImageDestinationRef destination=NULL;
    int result=-1;
    if(!space || !provider)goto done;
    image=CGImageCreate(edge,edge,8,24,edge*3,space,kCGBitmapByteOrderDefault,provider,NULL,false,kCGRenderingIntentDefault);
    if(!image)goto done;
    data=CFDataCreateMutable(NULL,0);if(!data)goto done;
    destination=CGImageDestinationCreateWithData(data,CFSTR("public.jpeg"),1,NULL);
    if(!destination)goto done;
    CGImageDestinationAddImage(destination,image,NULL);
    if(!CGImageDestinationFinalize(destination))goto done;
    *size=(size_t)CFDataGetLength(data);*out=malloc(*size);if(!*out)goto done;
    CFDataGetBytes(data,CFRangeMake(0,(CFIndex)*size),*out);result=0;
 done:
    if(destination)CFRelease(destination);if(data)CFRelease(data);if(image)CGImageRelease(image);
    if(provider)CGDataProviderRelease(provider);if(space)CGColorSpaceRelease(space);free(rgb);
    return result;
}
