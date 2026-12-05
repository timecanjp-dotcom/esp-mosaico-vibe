#include "platform_photo_thumbnail.h"
#include "driver/jpeg_decode.h"
#include "driver/jpeg_encode.h"
#include "mosaico_media_v1.h"
#include <stdlib.h>
#include <unistd.h>

enum { THUMB_EDGE=96, THUMB_PIXELS=THUMB_EDGE*THUMB_EDGE, THUMB_MAX=32768, ORIGINAL_EDGE=480 };
struct platform_photo_thumbnail {
    jpeg_decoder_handle_t decoder;
    jpeg_encoder_handle_t encoder;
    uint8_t *input,*decoded,*pixels,*output;
    size_t decoded_capacity,output_capacity;
};

void platform_photo_thumbnail_destroy(platform_photo_thumbnail_t *s)
{
    if (!s) return;
    if (s->decoder) jpeg_del_decoder_engine(s->decoder);
    if (s->encoder) jpeg_del_encoder_engine(s->encoder);
    free(s->input);free(s->decoded);free(s->pixels);free(s->output);free(s);
}

platform_photo_thumbnail_t *platform_photo_thumbnail_create(void)
{
    platform_photo_thumbnail_t *s=calloc(1,sizeof(*s));
    if (!s) return NULL;
    const jpeg_decode_engine_cfg_t decoder={.timeout_ms=750};
    const jpeg_encode_engine_cfg_t encoder={.timeout_ms=750};
    const jpeg_decode_memory_alloc_cfg_t dec_in={.buffer_direction=JPEG_DEC_ALLOC_INPUT_BUFFER};
    const jpeg_decode_memory_alloc_cfg_t dec_out={.buffer_direction=JPEG_DEC_ALLOC_OUTPUT_BUFFER};
    const jpeg_encode_memory_alloc_cfg_t enc_in={.buffer_direction=JPEG_ENC_ALLOC_INPUT_BUFFER};
    const jpeg_encode_memory_alloc_cfg_t enc_out={.buffer_direction=JPEG_ENC_ALLOC_OUTPUT_BUFFER};
    size_t input_size=0,pixel_size=0;
    if (jpeg_new_decoder_engine(&decoder,&s->decoder)!=ESP_OK
        || jpeg_new_encoder_engine(&encoder,&s->encoder)!=ESP_OK) goto fail;
    s->input=jpeg_alloc_decoder_mem(MOSAICO_PHOTO_JPEG_MAX,&dec_in,&input_size);
    s->decoded=jpeg_alloc_decoder_mem(ORIGINAL_EDGE*ORIGINAL_EDGE*2,&dec_out,&s->decoded_capacity);
    s->pixels=jpeg_alloc_encoder_mem(THUMB_PIXELS*3,&enc_in,&pixel_size);
    s->output=jpeg_alloc_encoder_mem(THUMB_MAX,&enc_out,&s->output_capacity);
    if (s->input && s->decoded && s->pixels && s->output && input_size>=MOSAICO_PHOTO_JPEG_MAX
        && s->decoded_capacity>=ORIGINAL_EDGE*ORIGINAL_EDGE*2 && pixel_size>=THUMB_PIXELS*3
        && s->output_capacity>=THUMB_MAX) return s;
fail:
    platform_photo_thumbnail_destroy(s);return NULL;
}

size_t platform_photo_thumbnail_make(platform_photo_thumbnail_t *s,int fd,size_t length,const uint8_t **out)
{
    if (!s || length<4 || length>MOSAICO_PHOTO_JPEG_MAX) return 0;
    for (size_t offset=0;offset<length;) {
        ssize_t got=read(fd,s->input+offset,length-offset);
        if (got<=0) return 0;
        offset+=(size_t)got;
    }
    jpeg_decode_picture_info_t info;
    if (jpeg_decoder_get_info(s->input,(uint32_t)length,&info)!=ESP_OK || info.width!=info.height
        || (info.width!=240 && info.width!=ORIGINAL_EDGE)) return 0;
    const jpeg_decode_cfg_t decode={.output_format=JPEG_DECODE_OUT_FORMAT_RGB565,
        .rgb_order=JPEG_DEC_RGB_ELEMENT_ORDER_RGB,.conv_std=JPEG_YUV_RGB_CONV_STD_BT601};
    uint32_t decoded=0;
    if (jpeg_decoder_process(s->decoder,&decode,s->input,(uint32_t)length,s->decoded,
                             (uint32_t)s->decoded_capacity,&decoded)!=ESP_OK
        || decoded!=info.width*info.height*2) return 0;
    const uint16_t *source=(const uint16_t *)s->decoded;
    for (unsigned y=0;y<THUMB_EDGE;++y) {
        const uint16_t *row=source+(y*info.height/THUMB_EDGE)*info.width;
        for (unsigned x=0;x<THUMB_EDGE;++x) {
            const uint16_t pixel=row[x*info.width/THUMB_EDGE];
            uint8_t *dest=s->pixels+(y*THUMB_EDGE+x)*3;
            /* The ESP32-S31 JPEG RGB888 input is BGR24. */
            dest[0]=(uint8_t)((pixel&31)*255/31);
            dest[1]=(uint8_t)(((pixel>>5)&63)*255/63);
            dest[2]=(uint8_t)((pixel>>11)*255/31);
        }
    }
    const jpeg_encode_cfg_t encode={.width=THUMB_EDGE,.height=THUMB_EDGE,.src_type=JPEG_ENCODE_IN_FORMAT_RGB888,
        .sub_sample=JPEG_DOWN_SAMPLING_YUV420,.image_quality=65,.pixel_reverse=false};
    uint32_t size=0;
    if (jpeg_encoder_process(s->encoder,&encode,s->pixels,THUMB_PIXELS*3,s->output,
                             (uint32_t)s->output_capacity,&size)!=ESP_OK || size<4 || size>THUMB_MAX) return 0;
    *out=s->output;return size;
}
