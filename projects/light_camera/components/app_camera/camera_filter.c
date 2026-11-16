#include "app_camera.h"
static unsigned clip(int value) { return value<0 ? 0u : value>255 ? 255u : (unsigned)value; }
void app_camera_filter(uint16_t *pixels,size_t count,unsigned filter)
{
    if (!pixels || filter==0 || filter>=CAMERA_FILTERS) return;
    for (size_t i=0;i<count;++i) {
        unsigned p=pixels[i];
        int r=(int)((p>>11)*255/31),g=(int)(((p>>5)&63)*255/63),b=(int)((p&31)*255/31);
        int y=(77*r+150*g+29*b)>>8;
        switch (filter) {
        case 1: r=y;g=y;b=y;break;
        case 2: r+=24;g+=6;b-=18;break;
        case 3: r-=16;g+=4;b+=24;break;
        case 4: r=(y*110)/100+15;g=y+3;b=(y*82)/100;break;
        default: break;
        }
        pixels[i]=(uint16_t)(((clip(r)>>3)<<11)|((clip(g)>>2)<<5)|(clip(b)>>3));
    }
}
