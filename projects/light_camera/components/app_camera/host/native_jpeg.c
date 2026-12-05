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

/* Desktop ImageIO counterpart to the device JPEG decoder. */
int camera_native_decode(const uint8_t *bytes,size_t size,uint16_t *pixels)
{
    CFDataRef data=CFDataCreate(NULL,bytes,(CFIndex)size);if(!data)return -1;
    CGImageSourceRef source=CGImageSourceCreateWithData(data,NULL);
    CGImageRef image=source ? CGImageSourceCreateImageAtIndex(source,0,NULL) : NULL;
    CGColorSpaceRef space=CGColorSpaceCreateDeviceRGB();
    uint8_t *rgba=NULL;CGContextRef bitmap=NULL;int result=-1;
    if(!image || !space || CGImageGetWidth(image)!=480 || CGImageGetHeight(image)!=480)goto done;
    rgba=malloc(480*480*4);if(!rgba)goto done;
    bitmap=CGBitmapContextCreate(rgba,480,480,8,480*4,space,kCGImageAlphaNoneSkipLast|kCGBitmapByteOrder32Big);
    if(!bitmap)goto done;
    CGContextDrawImage(bitmap,CGRectMake(0,0,480,480),image);
    for(unsigned i=0;i<480*480;++i)
        pixels[i]=(uint16_t)(((rgba[i*4]>>3)<<11)|((rgba[i*4+1]>>2)<<5)|(rgba[i*4+2]>>3));
    result=0;
 done:
    if(bitmap)CGContextRelease(bitmap);free(rgba);if(space)CGColorSpaceRelease(space);
    if(image)CGImageRelease(image);if(source)CFRelease(source);CFRelease(data);return result;
}
