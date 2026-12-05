#include "app_camera.h"
static unsigned clip(int value) { return value<0 ? 0u : value>255 ? 255u : (unsigned)value; }
static int contrast(int value) { return value<128 ? value*value/128 : 255-(255-value)*(255-value)/128; }
enum { RGB565_COLORS = UINT16_MAX + 1 };

/* The foreground camera task owns this cache. The ELF loader places it in
 * PSRAM and releases it when the App unloads. Cache only the active filter. */
static uint16_t lookup[RGB565_COLORS];
static unsigned cached_filter;

static uint16_t filter_color(unsigned p, unsigned filter)
{
    int r=(int)((p>>11)*255/31),g=(int)(((p>>5)&63)*255/63),b=(int)((p&31)*255/31);
    if (filter == MOSAICO_FILTER_FUJI_CC) {
        int y=(77*r+150*g+29*b)>>8;
        int tone=(contrast(y)+y)/2,shadow=(255-y)/32,highlight=y/32;
        r=tone+(r-y)*3/4+highlight-shadow;
        g=tone+(g-y)*3/4+shadow/2;
        b=tone+(b-y)*2/3+shadow-highlight;
    } else {
        int luminance=(96*r+134*g+26*b)>>8;
        r=g=b=contrast(luminance);
    }
    return (uint16_t)(((clip(r)>>3)<<11)|((clip(g)>>2)<<5)|(clip(b)>>3));
}

void app_camera_filter(uint16_t *pixels, size_t count, unsigned filter)
{
    if (!pixels || !count || (filter != MOSAICO_FILTER_FUJI_CC &&
                              filter != MOSAICO_FILTER_LEICA_MONO)) return;
    if (cached_filter != filter) {
        for (unsigned color = 0; color < RGB565_COLORS; ++color)
            lookup[color] = filter_color(color, filter);
        cached_filter = filter;
    }
    for (size_t i = 0; i < count; ++i)
        pixels[i] = lookup[pixels[i]];
}
