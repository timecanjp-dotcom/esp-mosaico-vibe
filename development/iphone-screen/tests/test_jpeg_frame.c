#include "jpeg_frame.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const uint8_t baseline[] = {
    0xff,0xd8, 0xff,0xe0,0,2,
    0xff,0xc0,0,17,8,1,0xe0,1,0xe0,3,1,0x22,0,2,0x11,1,3,0x11,1,
    0xff,0xda,0,2,0,0xff,0xd9
};
int main(int argc, char **argv)
{
    assert(jpeg_frame_valid(baseline, sizeof baseline));
    assert(!jpeg_frame_valid(NULL, 10));
    for (size_t i = 0; i < sizeof baseline; i++)
        assert(!jpeg_frame_valid(baseline, i));
    uint8_t copy[sizeof baseline];
    memcpy(copy, baseline, sizeof copy);
    copy[11] = 0; copy[12] = 240; copy[13] = 0; copy[14] = 240;
    assert(jpeg_frame_valid(copy, sizeof copy));
    copy[14] = 224;
    assert(!jpeg_frame_valid(copy, sizeof copy));
    memcpy(copy, baseline, sizeof copy);
    copy[7] = 0xc2; /* progressive */
    assert(!jpeg_frame_valid(copy, sizeof copy));
    memcpy(copy, baseline, sizeof copy);
    copy[14] = 0xdf; /* wrong width */
    assert(!jpeg_frame_valid(copy, sizeof copy));
    memcpy(copy, baseline, sizeof copy);
    copy[4] = 0xff; /* segment overrun */
    assert(!jpeg_frame_valid(copy, sizeof copy));
    for (int round = 0; round < 20000; round++) {
        for (size_t j = 0; j < sizeof copy; j++) copy[j] = rand() & 255;
        (void)jpeg_frame_valid(copy, sizeof copy);
    }
    if (argc == 2) {
        FILE *file = fopen(argv[1], "rb");
        assert(file);
        uint8_t *jpeg = malloc(262145);
        assert(jpeg);
        size_t size = fread(jpeg, 1, 262145, file);
        assert(jpeg_frame_valid(jpeg, size));
        fclose(file);
        free(jpeg);
        puts("ImageIO-generated baseline JPEG accepted");
    }
    puts("JPEG preflight: bounds, truncation, profile, dimensions and random input passed");
}
