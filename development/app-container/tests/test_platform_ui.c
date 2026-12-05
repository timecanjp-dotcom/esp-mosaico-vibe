#include "platform_ui_test_types.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
struct queue {uint16_t events[16];unsigned read,write;};
struct session {int live;};
static struct session session;
static void (*on_event)(void *,const esp_gsp_event_t *,void *);
static void *callback;
static int fail_alloc,fail_suspend,fail_start,fail_prepare,fail_resume,fail_image,fail_hub;
static unsigned queues,homes,starts,stops;
static unsigned char bundle[64];
struct esp_gsp_deployable_bundle {const void *bytes;};
static struct esp_gsp_deployable_bundle metadata;
static int bundle_status;
int esp_gsp_deployable_bundle_open(const void *bytes,size_t size,bool crc,esp_gsp_deployable_bundle_t **out)
{
 assert(bytes!=bundle && size==sizeof(bundle) && crc && !metadata.bytes);
 if(bundle_status)return bundle_status;
 metadata.bytes=bytes;*out=&metadata;return ESP_GSP_OK;
}
int esp_gsp_deployable_bundle_make_config(const esp_gsp_deployable_bundle_t *m,esp_gsp_config_t *config)
{
 assert(m==&metadata && m->bytes);
 *config=(esp_gsp_config_t){.bundle=m->bytes,.bundle_size=sizeof(bundle),.has_directory=true};
 return ESP_GSP_OK;
}
void esp_gsp_deployable_bundle_close(esp_gsp_deployable_bundle_t *m)
{assert(m==&metadata && m->bytes && !session.live);m->bytes=NULL;}
static bool home(void *p){(void)p;++homes;return true;}
static int hub(void *p){(void)p;return fail_hub;}
void *heap_caps_aligned_alloc(size_t a,size_t n,unsigned f){assert(a==64 && f==3);return fail_alloc ? NULL : malloc(n);}
QueueHandle_t xQueueCreate(unsigned n,size_t s){assert(n==16 && s==2);++queues;return calloc(1,sizeof(struct queue));}
int xQueueSend(QueueHandle_t q,const void *e,unsigned w){assert(!w);if(q->write-q->read==16)return 0;q->events[q->write++%16]=*(uint16_t *)e;return 1;}
int xQueueReceive(QueueHandle_t q,void *e,unsigned w){assert(!w);if(q->write==q->read)return 0;*(uint16_t *)e=q->events[q->read++%16];return 1;}
void vQueueDelete(QueueHandle_t q){assert(queues);--queues;free(q);}
int platform_image_close(app_platform_t *p){if(fail_image)return MOSAICO_BUSY;p->canvas_visible=false;return 0;}
int app_orientation_set_ui(app_orientation_t *o,void *u,bool locked){if(o->paused)return -1;o->ui=u;o->locked=locked;return 0;}
void app_orientation_touch(app_orientation_t *o,bool p){(void)o;(void)p;}
bool app_navigation_touch(app_navigation_t *n,app_touch_phase_t p,int x,int y,unsigned c,uint64_t t){(void)n;(void)p;(void)x;(void)y;(void)c;(void)t;return false;}
int64_t esp_timer_get_time(void){return 0;}
int esp_gsp_on_event(void *u,void (*e)(void *,const esp_gsp_event_t *,void *),void *p){assert(u==(void *)2);on_event=e;callback=p;return fail_prepare;}
int esp_gsp_set_pointer_observer(void *u,void (*e)(void *,int,int,bool,void *),void *p){(void)e;(void)p;assert(u==(void *)2);return 0;}
int esp_gsp_get_visible(void *u,uint16_t b,bool *v){assert(u==(void *)2 && b==4);*v=true;return 0;}
int esp_gsp_set_visible(void *u,uint16_t b,bool v){(void)v;assert(u==(void *)2 && b==4);return 0;}
int esp_gsp_set_text(void *u,uint16_t b,const char *v){assert(u==(void *)2 && b==8 && v);return 0;}
int esp_gsp_component_set_position(void *u,uint32_t component,int32_t x,int32_t y)
{assert(u==(void *)2 && component==42 && x==10 && y==20);return ESP_GSP_OK;}
int esp_gsp_flush(void *u,unsigned t){assert(u==(void *)1 && t==2000);return 0;}
int esp_gsp_esp_lcd_suspend(void *u,esp_gsp_esp_lcd_session_t **out){assert(u==(void *)1 && !session.live);if(fail_suspend)return -1;session.live=1;*out=&session;return 0;}
int esp_gsp_esp_lcd_start_on_session_prepared(esp_gsp_esp_lcd_session_t *s,const esp_gsp_config_t *c,void (*prepare)(void *,void *),void *p,void **out)
{
 assert(s==&session && s->live && c->bundle!=bundle && c->bundle_size==64 && !memcmp(c->bundle,bundle,64));
 assert(c->has_directory==(bundle_status==ESP_GSP_OK));
 if(fail_start){s->live=0;return -1;}
 ++starts;*out=(void *)2;prepare(*out,p);return 0;
}
int esp_gsp_esp_lcd_resume(esp_gsp_esp_lcd_session_t *s,void *u,void **out)
{assert(s==&session && s->live && u==(void *)2);if(fail_resume)return -1;s->live=0;++stops;*out=(void *)1;on_event=NULL;callback=NULL;return 0;}
int platform_error(app_platform_t *p,const char *s,int e){(void)p;assert(s && e);return MOSAICO_ERROR;}
static void send(uint16_t action){esp_gsp_event_t e={.type=ESP_GSP_EVENT_CALL,.action_id=action};on_event((void *)2,&e,callback);}
int main(void)
{
 app_orientation_t orientation={.ui=(void *)1};
 app_platform_t p={.ui=(void *)1,.canvas_bind=1,.visible_bind=2,.orientation=&orientation,.return_home=home,.prepare_hub=hub};
 platform_ui_services(&p);mosaico_ui_v1 *u=&p.ui_service;
 mosaico_ui_config_v1 c={.size=sizeof(c),.bundle=bundle,.bundle_size=64,.canvas_bind=3,.visible_bind=4,.home_action=9};
 assert(u->open(&p,NULL)==MOSAICO_ERROR);c.bundle_size=2*1024*1024+1;assert(u->open(&p,&c)==MOSAICO_ERROR);c.bundle_size=64;
 c.reserved=1;assert(u->open(&p,&c)==MOSAICO_ERROR);c.reserved=0;
 for(unsigned failure=0;failure<5;++failure) {
   fail_alloc=failure==0;fail_image=failure==1;fail_suspend=failure==2;fail_start=failure==3;fail_prepare=failure==4;
   assert(u->open(&p,&c)!=0 && p.scene);
   fail_alloc=fail_image=fail_suspend=fail_start=fail_prepare=0;
   assert(u->close(&p)==0 && !p.scene && !queues && !session.live && p.ui==(void *)1 && orientation.ui==p.ui);
 }
 for(unsigned i=0;i<100;++i) {
   assert(u->open(&p,&c)==0 && p.ui==(void *)2 && orientation.ui==p.ui);
   assert(u->open(&p,&c)==MOSAICO_ERROR);
   uint16_t action;assert(u->next_event(&p,&action)==MOSAICO_BUSY);
   send(5);send(6);send(9);assert(homes==i+1);
   assert(u->next_event(&p,&action)==0 && action==5);assert(u->next_event(&p,&action)==0 && action==6);
   for(unsigned n=0;n<17;++n)send(5);
   assert(u->next_event(&p,&action)==MOSAICO_ERROR);
   assert(u->position(&p,42,10,20)==MOSAICO_OK);
   assert(u->text(&p,8,"App owned")==0);char long_text[514];memset(long_text,'x',513);long_text[513]=0;
   assert(u->text(&p,8,long_text)==MOSAICO_ERROR);
   assert(u->visible(&p,4,1)==0 && p.canvas_visible);assert(u->visible(&p,4,2)==MOSAICO_ERROR);
   orientation.paused=true;assert(u->close(&p)==MOSAICO_BUSY && p.scene && session.live);orientation.paused=false;
   fail_hub=1;assert(u->close(&p)==MOSAICO_BUSY && p.scene);fail_hub=0;
   fail_resume=1;assert(u->close(&p)==MOSAICO_BUSY && p.scene && !orientation.ui);fail_resume=0;
   assert(u->close(&p)==0 && !p.scene && !queues && !session.live && p.ui==(void *)1 && orientation.ui==p.ui);
   assert(p.canvas_bind==1 && p.visible_bind==2 && !p.canvas_visible);
 }
 assert(u->position(&p,42,10,20)==MOSAICO_ERROR);
 bundle_status=ESP_FAIL;
 assert(u->open(&p,&c)==MOSAICO_ERROR && !session.live);
 assert(u->close(&p)==MOSAICO_OK);
 bundle_status=ESP_GSP_ERR_NOT_FOUND;
 assert(u->open(&p,&c)==MOSAICO_OK);
 assert(u->close(&p)==MOSAICO_OK);
 bundle_status=ESP_GSP_OK;
 strcpy(p.foreground_id,"hourglass");
 assert(u->open(&p,&c)==MOSAICO_OK && orientation.locked && orientation.ui==p.ui);
 assert(u->close(&p)==MOSAICO_OK && !orientation.locked && orientation.ui==p.ui);
 strcpy(p.foreground_id,"spirit_level");
 assert(u->open(&p,&c)==MOSAICO_OK && !orientation.locked && orientation.ui==p.ui);
 assert(u->close(&p)==MOSAICO_OK);
 assert(starts==stops && u->close(&p)==0);
 puts("App UI: copied bundles, failed starts, events, overflow, close fences and 100 complete unload cycles passed");
}
