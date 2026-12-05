#include "camera_sound.h"
#ifndef MOSAICO_CAMERA_HOST_TEST
#include "bsp/esp_mosaico.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#endif
#include <stdlib.h>
enum { SHUTTER_SAMPLE_RATE=48000, SHUTTER_FRAMES=2880, SHUTTER_CHANNELS=2,
       SHUTTER_VOLUME=80, ALIGNMENT_VOLUME=65, ALIGNMENT_PERIOD=48,
       ALIGNMENT_ATTACK=240, ALIGNMENT_RELEASE=720, ALIGNMENT_AMPLITUDE=5600 };

static int sound_open(camera_sound_t *s, bool alignment)
{
    if (!s || s->opened) return s && s->opened ? ESP_OK : ESP_FAIL;
    /* Codec writes copy into I2S DMA; samples must not consume DMA-capable RAM. */
    s->samples=heap_caps_malloc(SHUTTER_FRAMES*SHUTTER_CHANNELS*sizeof(*s->samples),
                              MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if (!s->samples) return ESP_FAIL;
    if (alignment) {
        for (unsigned i=0;i<SHUTTER_FRAMES;++i) {
            int phase=(int)(i % ALIGNMENT_PERIOD);
            int wave=phase<ALIGNMENT_PERIOD/2 ? phase : ALIGNMENT_PERIOD-phase;
            wave=wave*2-ALIGNMENT_PERIOD/2;
            unsigned envelope=i<ALIGNMENT_ATTACK ? i*ALIGNMENT_RELEASE/ALIGNMENT_ATTACK :
                i>=SHUTTER_FRAMES-ALIGNMENT_RELEASE ? SHUTTER_FRAMES-1-i : ALIGNMENT_RELEASE;
            int16_t sample=(int16_t)(wave*ALIGNMENT_AMPLITUDE*(int)envelope/
                                    (ALIGNMENT_PERIOD/2*ALIGNMENT_RELEASE));
            s->samples[i*2]=s->samples[i*2+1]=sample;
        }
    } else {
        uint32_t noise=0x6d2b79f5;int previous=0;
        for (unsigned i=0;i<SHUTTER_FRAMES;++i) {
            noise=noise*1664525u+1013904223u;
            int current=(int)(noise>>17)-16384;
            unsigned t=i<960 ? i : i>=1440 && i<2400 ? i-1440 : 960;
            unsigned envelope=t<12 ? t*80 : t<960 ? 960-t : 0;
            int16_t value=(int16_t)(((current-previous)/4)*(int)envelope/960);
            s->samples[i*2]=s->samples[i*2+1]=value;previous=current;
        }
    }
    s->speaker=bsp_audio_codec_speaker_init();
    if (!s->speaker) return ESP_FAIL;
    esp_codec_dev_sample_info_t info={.sample_rate=SHUTTER_SAMPLE_RATE,
        .bits_per_sample=16,.channel=SHUTTER_CHANNELS,.channel_mask=0};
    if (esp_codec_dev_open(s->speaker,&info)!=ESP_CODEC_DEV_OK) return ESP_FAIL;
    s->opened=true;
    if (esp_codec_dev_set_out_vol(s->speaker,alignment ? ALIGNMENT_VOLUME : SHUTTER_VOLUME)!=ESP_CODEC_DEV_OK) return ESP_FAIL;
    return esp_codec_dev_set_out_mute(s->speaker,false)==ESP_CODEC_DEV_OK ? ESP_OK : ESP_FAIL;
}
int camera_sound_open(camera_sound_t *s)
{
    return sound_open(s,false);
}
static int sound_play(camera_sound_t *s)
{
    if (!s || !s->opened || !s->samples) return ESP_FAIL;
    if (esp_codec_dev_write(s->speaker,s->samples,
        SHUTTER_FRAMES*SHUTTER_CHANNELS*sizeof(*s->samples))!=ESP_CODEC_DEV_OK) return ESP_FAIL;
    return ESP_OK;
}
int camera_sound_play(camera_sound_t *s)
{
    if (sound_play(s)!=ESP_OK) return ESP_FAIL;
    ESP_LOGI("shutter_sound","Audio queued: frames=%u volume=%u",SHUTTER_FRAMES,SHUTTER_VOLUME);
    return ESP_OK;
}
int camera_sound_close(camera_sound_t *s)
{
    if (!s) return ESP_FAIL;
    if (s->opened && esp_codec_dev_close(s->speaker)!=ESP_CODEC_DEV_OK) return ESP_FAIL;
    s->opened=false;free(s->samples);s->samples=NULL;s->speaker=NULL;return ESP_OK;
}

int alignment_sound_play(camera_sound_t *s)
{
    if (!s->opened && sound_open(s,true)!=ESP_OK) {
        (void)camera_sound_close(s);
        return ESP_FAIL;
    }
    int result=sound_play(s);
    if (result==ESP_OK) ESP_LOGI("level_sound","Alignment cue queued");
    return result;
}
