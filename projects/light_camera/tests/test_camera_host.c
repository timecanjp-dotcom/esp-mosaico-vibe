#include "camera_sound.h"
#include "camera_host_test_types.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
const char *camera_test_root;
static size_t available=2000000;
static time_t wall_time;
time_t camera_test_time(time_t *out)
{
    if(out)*out=wall_time;
    return wall_time;
}

static bool fail_open,fail_return,fail_fence,fail_alloc,fail_submit,fail_encode;
static unsigned sensors,encoders,returned,ppas,started;
static unsigned motion_discards;
static bool motion_frame_timeout;
static bool flash_on;
void *heap_caps_malloc(size_t bytes,unsigned caps)
{assert(caps==(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));return malloc(bytes);}
int mosaico_camera_flash_trigger(mosaico_camera_handle_t h){assert(h && started);flash_on=true;return ESP_OK;}
int mosaico_camera_flash_stop(mosaico_camera_handle_t h){assert(h);flash_on=false;return ESP_OK;}
static unsigned degrees=180;
static bool fail_ppa,fail_convert,fail_ppa_close,fail_cache;
static unsigned sounds,audio_open,audio_errors;
static int expected_volume=80;
static bool fail_audio_open,fail_audio_write,fail_audio_close;
static bool audio_unmuted,fail_audio_volume,fail_audio_unmute;
static bool keys_online=true,keys_active;
static unsigned keys_starts;static uint32_t key_events;static int64_t now_us;
static uint8_t stored_front,pending_front;
static bool have_front,expected_front;
static int fail_facing_read,fail_facing_write,fail_facing_commit;
int nvs_open(const char *name,int mode,nvs_handle_t *out)
{assert(!strcmp(name,"cam_view"));if(mode==NVS_READONLY && fail_facing_read)return ESP_FAIL;*out=1;return 0;}
int nvs_get_u8(nvs_handle_t h,const char *key,uint8_t *v)
{assert(h==1 && !strcmp(key,"front"));if(!have_front)return ESP_ERR_NVS_NOT_FOUND;*v=stored_front;return 0;}
int nvs_set_u8(nvs_handle_t h,const char *key,uint8_t v)
{assert(h==1 && !strcmp(key,"front") && v<=1);if(fail_facing_write)return ESP_FAIL;pending_front=v;return 0;}
int nvs_commit(nvs_handle_t h)
{assert(h==1);if(fail_facing_commit)return ESP_FAIL;stored_front=pending_front;have_front=true;return 0;}
void nvs_close(nvs_handle_t h) {assert(h==1);}
int64_t esp_timer_get_time(void) {return now_us;}
int mosaico_interact_keys_start(void) {++keys_starts;return keys_online ? ESP_OK : ESP_ERR_TIMEOUT;}
void mosaico_interact_keys_set_active(bool active) {keys_active=active;key_events=0;}
int mosaico_interact_keys_take(uint32_t *events) {*events=keys_active ? key_events : 0;key_events=0;return ESP_OK;}
esp_codec_dev_handle_t bsp_audio_codec_speaker_init(void) {return &audio_open;}
int esp_codec_dev_open(esp_codec_dev_handle_t h,esp_codec_dev_sample_info_t *info)
{assert(h && !audio_open && info->sample_rate==48000 && info->channel==2 && info->bits_per_sample==16);if(fail_audio_open)return ESP_FAIL;audio_open=1;return 0;}
int esp_codec_dev_set_out_vol(esp_codec_dev_handle_t h,int volume) {assert(h && audio_open && volume==expected_volume);return fail_audio_volume ? ESP_FAIL : 0;}
int esp_codec_dev_set_out_mute(esp_codec_dev_handle_t h,bool mute)
{assert(h && audio_open && !mute);if(fail_audio_unmute)return ESP_FAIL;audio_unmuted=true;return ESP_OK;}
int esp_codec_dev_write(esp_codec_dev_handle_t h,void *data,int bytes)
{
 assert(h && audio_open && audio_unmuted && bytes==2880*2*2);const int16_t *s=data;unsigned nonzero=0;
 for(unsigned i=0;i<2880;++i){assert(s[i*2]==s[i*2+1] && s[i*2]>=-8192 && s[i*2]<=8192);nonzero+=s[i*2]!=0;}
 assert(s[0]==0 && s[5759]==0 && nonzero>1000);if(fail_audio_write)return ESP_FAIL;++sounds;return 0;
}
int esp_codec_dev_close(esp_codec_dev_handle_t h) {assert(h && audio_open);if(fail_audio_close)return ESP_FAIL;audio_open=0;audio_unmuted=false;return 0;}
static void (*callbacks[2])(void *);
static void *contexts[2];
static const uint8_t uyvy[640*480*2]={90,81,240,81,90,81,240,81};
int ppa_register_client(const ppa_client_config_t *config,ppa_client_handle_t *out)
{assert(config->oper_type==PPA_OPERATION_SRM);if(fail_ppa)return ESP_FAIL;*out=malloc(1);assert(*out);++ppas;return 0;}
int ppa_unregister_client(ppa_client_handle_t h)
{assert(h && ppas);if(fail_ppa_close)return ESP_FAIL;free(h);--ppas;return 0;}
int bsp_display_get_rotation(void) {return (int)degrees;}
int esp_cache_msync(void *p,size_t bytes,int flags) {assert(p && bytes && flags);return fail_cache ? ESP_FAIL : 0;}
static void check_camera_orientation(const ppa_srm_oper_config_t *t)
{
 /* Pixel scan rotation is clockwise; PPA rotation is counterclockwise. */
 for(unsigned axis=0;axis<2;++axis) {
  int x=axis==0,y=axis==1;
  /* Physical hinge preserves sensor X and reverses sensor Y when folded. */
  if(expected_front)y=-y;
  for(unsigned turn=0;turn<(unsigned)t->rotation_angle;++turn){int previous=x;x=y;y=-previous;}
  if(t->mirror_x)x=-x;
  if(t->mirror_y)y=-y;
  for(unsigned turn=0;turn<degrees/90;++turn){int previous=x;x=-y;y=previous;}
  assert(x==-(int)axis && y==-(int)(1-axis));
 }
}
int ppa_do_scale_rotate_mirror(ppa_client_handle_t h,const ppa_srm_oper_config_t *t)
{
 assert(h && t->in.buffer==uyvy && t->in.pic_w==640 && t->in.pic_h==480);
 assert(t->in.block_w==480 && t->in.block_h==480 && t->in.block_offset_x==80 && t->in.block_offset_y==0);
 assert(t->out.pic_w==480 && t->out.pic_h==480 && t->out.buffer_size>=480*480*2);
 check_camera_orientation(t);
 assert(t->scale_x==1.0f && t->scale_y==1.0f && t->mode==PPA_TRANS_MODE_BLOCKING);
 if(fail_convert)return ESP_FAIL;
 uint16_t *out=(void *)t->out.buffer;for(unsigned i=0;i<480*480;++i)out[i]=0xf800;
 return 0;
}
int platform_error(app_platform_t *p,const char *stage,int e) { (void)p;(void)e;if(!strcmp(stage,"shutter sound"))++audio_errors;return MOSAICO_ERROR; }
int esp_littlefs_info(const char *label,size_t *total,size_t *used)
{ assert(!strcmp(label,"app_store"));*total=4000000;*used=*total-available;return 0; }
void *heap_caps_aligned_alloc(size_t alignment,size_t size,unsigned flags)
{ assert(started && alignment>=64);(void)flags;return fail_alloc ? NULL : malloc(size); }
int esp_gsp_canvas_try_push(void *ui,uint16_t bind,const void *pixels,size_t stride,void (*release)(void *),void *context)
{
    (void)ui;(void)bind;assert(pixels && stride==960);if(fail_submit)return ESP_GSP_ERR_TIMEOUT;
    for(unsigned i=0;i<2;++i)if(!callbacks[i]){callbacks[i]=release;contexts[i]=context;return 0;}
    assert(!"overwritten outstanding display frame");return -1;
}
int platform_image_close(app_platform_t *p)
{
    if(fail_fence)return MOSAICO_BUSY;
    for(unsigned i=0;i<2;++i){if(callbacks[i]){callbacks[i](contexts[i]);callbacks[i]=NULL;}
        free(p->rgb[i].bytes);p->rgb[i].bytes=NULL;p->rgb[i].capacity=0;}
    p->canvas_active=false;p->canvas_visible=false;return 0;
}
int mosaico_camera_new(const mosaico_camera_config_t *config,mosaico_camera_handle_t *out)
{ assert(config->frame_timeout_ms==30 && config->width==640 && config->height==480);*out=calloc(1,sizeof(bool));++sensors;return 0; }
int mosaico_camera_open(mosaico_camera_handle_t h) { assert(h);return fail_open ? ESP_FAIL : 0; }
int mosaico_camera_start_stream(mosaico_camera_handle_t h) { assert(h);*(bool *)h=true;++started;return 0; }
int mosaico_camera_get_frame(mosaico_camera_handle_t h,mosaico_camera_frame_t *frame)
{ assert(h);if(motion_frame_timeout)return ESP_ERR_TIMEOUT;*frame=(mosaico_camera_frame_t){.data=uyvy,.size=sizeof(uyvy),.width=640,.height=480,.bytes_per_line=0,.pixel_format=V4L2_PIX_FMT_UYVY};return 0; }
int mosaico_camera_discard_frames(mosaico_camera_handle_t h,uint32_t count)
{ assert(h && count==1);++motion_discards;return ESP_OK; }
bool platform_motion_camera_selected(const app_platform_t *p)
{return !strcmp(p->foreground_id,"motion_camera");}
int mosaico_camera_return_frame(mosaico_camera_handle_t h,const mosaico_camera_frame_t *frame)
{ assert(h && frame->data==uyvy);if(fail_return)return ESP_FAIL;++returned;return 0; }
int mosaico_camera_del(mosaico_camera_handle_t h) { assert(h && sensors);if(*(bool *)h)--started;free(h);--sensors;return 0; }
void *jpeg_alloc_encoder_mem(size_t size,const jpeg_encode_memory_alloc_cfg_t *config,size_t *capacity)
{ (void)config;*capacity=size;return fail_alloc ? NULL : malloc(size); }
int jpeg_new_encoder_engine(const jpeg_encode_engine_cfg_t *config,jpeg_encoder_handle_t *out)
{ assert(config->timeout_ms==1000);*out=malloc(1);++encoders;return 0; }
int jpeg_del_encoder_engine(jpeg_encoder_handle_t h) { assert(h && encoders);free(h);--encoders;return 0; }
int jpeg_encoder_process(jpeg_encoder_handle_t h,const jpeg_encode_cfg_t *config,const uint8_t *pixels,uint32_t length,uint8_t *out,uint32_t capacity,uint32_t *size)
{ assert(h && config->width==480 && config->height==480 && pixels && length==480*480*3 && capacity>=262144);
  assert(pixels[0]<8 && pixels[1]<8 && pixels[2]>245);
  if(fail_encode)return ESP_FAIL;out[0]=0xff;out[1]=0xd8;out[2]=0xff;out[3]=0xd9;*size=4;return 0; }
int platform_photo_share_view(void *p,mosaico_photo_share_view *v){(void)p;(void)v;return 0;}
int platform_photo_review_view(void *p,mosaico_photo_review_view *v){(void)p;(void)v;return 0;}
int main(void)
{
    char temporary[]="/tmp/mosaico-camera-XXXXXX";camera_test_root=mkdtemp(temporary);assert(camera_test_root);
    char path[112];snprintf(path,sizeof(path),"%s/light_camera",camera_test_root);assert(mkdir(path,0700)==0);
    app_platform_t *p=calloc(1,sizeof(*p));assert(p);strcpy(p->foreground_id,"light_camera");
    platform_camera_services(p);mosaico_media_v1 *m=&p->media;
    assert(m->open_camera(p)==0 && sensors==1);
    assert(m->open_camera(p)==0 && sensors==1);
    assert(keys_active);
    assert(!m->show_camera);
    key_events=MOSAICO_INTERACT_KEY_L;assert(m->actions(p)==MOSAICO_ACTION_SHUTTER && keys_starts==1);
    assert(m->actions(p)==0);
    key_events=MOSAICO_INTERACT_KEY_R;assert(m->actions(p)==MOSAICO_ACTION_FILTER);
    key_events=MOSAICO_INTERACT_KEY_L|MOSAICO_INTERACT_KEY_R;
    assert(m->actions(p)==(MOSAICO_ACTION_SHUTTER|MOSAICO_ACTION_FILTER));
    uint16_t *pixels=NULL;assert(m->take_frame(p,&pixels)==0 && returned==1);
    assert(m->set_flash(p,1)==0 && flash_on);
    assert(m->take_frame(p,&pixels)==MOSAICO_ERROR);
    assert(m->close(p)==MOSAICO_BUSY && sensors==1);
    assert(!flash_on);
    assert(m->present_frame(p,pixels)==0);assert(m->present_frame(p,pixels)==0);
    assert(m->present_frame(p,pixels)==MOSAICO_BUSY);
    const uint8_t *jpeg=NULL;size_t size=0;
    assert(m->encode_frame(p,pixels,&jpeg,&size)==0 && size==4);
    assert(m->begin_file(p)==0 && m->write_file(p,jpeg,size)==0 && m->finish_file(p,1)==0);
    assert(sounds==1);
    snprintf(path,sizeof(path),"%s/light_camera/data/IMG_00000001.jpg",camera_test_root);
    struct stat st;assert(stat(path,&st)==0 && st.st_size==4);
    assert(m->return_frame(p,pixels)==0);
    fail_fence=true;assert(m->close(p)==MOSAICO_BUSY && sensors==1 && encoders==1);
    fail_fence=false;assert(m->close(p)==0 && sensors==0 && encoders==0 && !p->camera);
    fail_open=true;assert(m->open_camera(p)==MOSAICO_ERROR && sensors==1);
    assert(m->close(p)==0 && sensors==0);fail_open=false;
    fail_alloc=true;assert(m->open_camera(p)==MOSAICO_ERROR && sensors==1 && started==1);
    assert(m->close(p)==0);fail_alloc=false;
    assert(m->open_camera(p)==0);fail_return=true;
    assert(m->take_frame(p,&pixels)==MOSAICO_ERROR);assert(m->close(p)==MOSAICO_BUSY && sensors==1);
    fail_return=false;assert(m->close(p)==0 && sensors==0);
    assert(m->open_camera(p)==0);available=1;assert(m->begin_file(p)==MOSAICO_ERROR);available=2000000;
    assert(m->begin_file(p)==0 && m->write_file(p,"test",4)==0 && m->finish_file(p,0)==0);
    snprintf(path,sizeof(path),"%s/light_camera/data/IMG_00000002.jpg.part",camera_test_root);
    assert(stat(path,&st)==0 && st.st_size==4);assert(m->close(p)==0);
    assert(m->open_camera(p)==0);assert(m->begin_file(p)==0);
    fail_audio_write=true;
    assert(m->write_file(p,"more",4)==0 && m->finish_file(p,1)==0);
    fail_audio_write=false;assert(audio_errors==1 && sounds==1);
    snprintf(path,sizeof(path),"%s/light_camera/data/IMG_00000003.jpg",camera_test_root);assert(stat(path,&st)==0);
    assert(m->close(p)==0 && sensors==0 && encoders==0);
    for(degrees=0;degrees<360;degrees+=90) {
        assert(m->open_camera(p)==0);assert(m->take_frame(p,&pixels)==0);
        assert(m->return_frame(p,pixels)==0 && m->close(p)==0 && ppas==0);
    }
    for(unsigned front=0;front<2;++front) for(degrees=0;degrees<360;degrees+=90) {
        stored_front=(uint8_t)front;have_front=true;expected_front=front!=0;
        assert(m->open_camera(p)==0);
        assert(m->take_frame(p,&pixels)==0);assert(m->flip_camera(p)==MOSAICO_BUSY);
        assert(m->return_frame(p,pixels)==0 && m->close(p)==0);
    }
    stored_front=0;expected_front=false;degrees=90;
    assert(m->open_camera(p)==0);
    fail_facing_write=1;assert(m->flip_camera(p)==MOSAICO_ERROR && stored_front==0);fail_facing_write=0;
    fail_facing_commit=1;assert(m->flip_camera(p)==MOSAICO_ERROR && stored_front==0);fail_facing_commit=0;
    assert(m->flip_camera(p)==0 && stored_front==1);expected_front=true;
    assert(m->take_frame(p,&pixels)==0 && m->return_frame(p,pixels)==0 && m->close(p)==0);
    assert(m->open_camera(p)==0);
    assert(m->take_frame(p,&pixels)==0 && m->return_frame(p,pixels)==0 && m->close(p)==0);
    stored_front=2;expected_front=false;assert(m->open_camera(p)==0);
    assert(m->take_frame(p,&pixels)==0 && m->return_frame(p,pixels)==0 && m->close(p)==0);
    stored_front=0;fail_facing_read=1;assert(m->open_camera(p)==0);
    assert(m->close(p)==0);fail_facing_read=0;
    fail_ppa=true;assert(m->open_camera(p)==MOSAICO_ERROR);assert(m->close(p)==0 && ppas==0);fail_ppa=false;
    assert(m->open_camera(p)==0);fail_convert=true;assert(m->take_frame(p,&pixels)==MOSAICO_ERROR);
    fail_convert=false;fail_ppa_close=true;assert(m->close(p)==MOSAICO_BUSY && ppas==1);
    fail_ppa_close=false;assert(m->close(p)==0 && ppas==0);
    fail_audio_open=true;assert(m->open_camera(p)==0);assert(m->close(p)==0 && !audio_open);fail_audio_open=false;
    fail_audio_volume=true;assert(m->open_camera(p)==0);assert(m->close(p)==0 && !audio_open);fail_audio_volume=false;
    fail_audio_unmute=true;assert(m->open_camera(p)==0);assert(m->close(p)==0 && !audio_open);fail_audio_unmute=false;
    assert(m->open_camera(p)==0);fail_audio_close=true;assert(m->close(p)==MOSAICO_BUSY && audio_open);
    fail_audio_close=false;assert(m->close(p)==0 && !audio_open);
    assert(m->open_camera(p)==0);fail_cache=true;assert(m->take_frame(p,&pixels)==MOSAICO_ERROR);
    fail_cache=false;assert(m->close(p)==0 && ppas==0 && !audio_open);
    assert(!keys_active);keys_online=false;now_us=0;
    assert(m->open_camera(p)==0);unsigned starts=keys_starts;
    assert(m->actions(p)==0 && keys_starts==starts+1);
    assert(m->actions(p)==0 && keys_starts==starts+1);
    now_us=999999;assert(m->actions(p)==0 && keys_starts==starts+1);
    now_us=1000000;assert(m->actions(p)==0 && keys_starts==starts+2);
    keys_online=true;now_us=2000000;assert(m->actions(p)==0 && keys_starts==starts+3);
    key_events=MOSAICO_INTERACT_KEY_L;assert(m->actions(p)==MOSAICO_ACTION_SHUTTER);
    assert(m->close(p)==0 && !keys_active);
    assert(!p->camera);p->photo_review=p;mosaico_interact_keys_set_active(true);
    key_events=MOSAICO_INTERACT_KEY_L|MOSAICO_INTERACT_KEY_R;
    assert(m->actions(p)==(MOSAICO_ACTION_SHUTTER|MOSAICO_ACTION_FILTER));
    p->photo_review=NULL;mosaico_interact_keys_set_active(false);
    strcpy(p->foreground_id,"motion_camera");
    p->motion_screen_blank=true;p->motion_gpio_ready=true;
    assert(m->open_camera(p)==0 && !keys_active);
    assert(platform_motion_camera_capture(p)==MOSAICO_BUSY && motion_discards==1);
    assert(platform_motion_camera_capture(p)==MOSAICO_BUSY && motion_discards==2);
    motion_frame_timeout=true;
    assert(platform_motion_camera_capture(p)==MOSAICO_BUSY && motion_discards==2);
    motion_frame_timeout=false;
    assert(platform_motion_camera_capture(p)==MOSAICO_OK && motion_discards==2);
    snprintf(path,sizeof(path),"%s/light_camera/data/IMG_00000004.jpg",camera_test_root);
    assert(stat(path,&st)==0 && st.st_size==4);unlink(path);
    assert(platform_motion_camera_capture(p)==MOSAICO_BUSY && motion_discards==3);
    assert(m->close(p)==0);
    wall_time=1704067200;
    assert(m->open_camera(p)==0);
    for(unsigned i=0;i<2;++i) {
        assert(m->begin_file(p)==0 && m->write_file(p,"JPEG",4)==0 && m->finish_file(p,1)==0);
        snprintf(path,sizeof(path),"%s/light_camera/data/IMG_%08u/2024-01-01-09-00-00%s.jpg",
                 camera_test_root,4+i,i ? "-02" : "");
        assert(stat(path,&st)==0 && st.st_size==4);
    }
    assert(m->close(p)==0);
    for(unsigned i=0;i<2;++i) {
        snprintf(path,sizeof(path),"%s/light_camera/data/IMG_%08u/2024-01-01-09-00-00%s.jpg",
                 camera_test_root,4+i,i ? "-02" : "");
        assert(unlink(path)==0);
        *strrchr(path,'/')=0;assert(rmdir(path)==0);
    }
    camera_sound_t cue={0};
    expected_volume=65;
    unsigned prior_sounds=sounds;
    fail_audio_open=true;
    assert(alignment_sound_play(&cue)==ESP_FAIL && !cue.samples && !audio_open);
    fail_audio_open=false;
    assert(alignment_sound_play(&cue)==ESP_OK && sounds==prior_sounds+1 && audio_open);
    assert(alignment_sound_play(&cue)==ESP_OK && sounds==prior_sounds+2);
    assert(camera_sound_close(&cue)==ESP_OK && !audio_open && !cue.samples);
    /* Remove only files this test created in its unique temporary directory. */
    snprintf(path,sizeof(path),"%s/light_camera/data/IMG_00000003.jpg",camera_test_root);unlink(path);
    snprintf(path,sizeof(path),"%s/light_camera/data/IMG_00000002.jpg.part",camera_test_root);unlink(path);
    snprintf(path,sizeof(path),"%s/light_camera/data/IMG_00000001.jpg",camera_test_root);unlink(path);
    snprintf(path,sizeof(path),"%s/light_camera/data",camera_test_root);rmdir(path);
    snprintf(path,sizeof(path),"%s/light_camera",camera_test_root);rmdir(path);rmdir(camera_test_root);free(p);
    puts("camera host: leases, display fences, failed starts, real file publication, non-overwrite and space checks passed");
}
