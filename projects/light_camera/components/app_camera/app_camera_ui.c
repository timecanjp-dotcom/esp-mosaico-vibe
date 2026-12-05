#include "app_camera_ui.h"
#include "camera_ui_ids.h"

static bool same(const void *a,const void *b,size_t size)
{
    const unsigned char *x=a,*y=b;
    for(size_t i=0;i<size;++i) if(x[i]!=y[i])return false;
    return true;
}
static void copy(void *a,const void *b,size_t size)
{
    unsigned char *x=a;const unsigned char *y=b;
    for(size_t i=0;i<size;++i)x[i]=y[i];
}
static char *append(char *out,const char *text)
{while(*text)*out++=*text++;*out=0;return out;}
static char *number(char *out,uint32_t value,unsigned digits)
{
    char reverse[10];unsigned count=0;
    do {reverse[count++]=(char)('0'+value%10);value/=10;} while(value);
    while(count<digits)reverse[count++]='0';
    while(count)*out++=reverse[--count];
    *out=0;return out;
}
static int text(app_camera_ui_t *s,uint16_t bind,const char *value)
{return s->service->text(s->service->context,bind,value);}
static int visible(app_camera_ui_t *s,uint16_t bind,bool value)
{return s->service->visible(s->service->context,bind,value);}
/* BUSY leaves the cache invalid so the next poll retries partial setters. */
#define UPDATE(call) do {int result=(call);if(result!=MOSAICO_OK){s->screen=0;return result==MOSAICO_BUSY ? MOSAICO_OK : MOSAICO_ERROR;}} while(0)
static uint32_t actions(void *context)
{
    app_camera_ui_t *s=context;uint32_t result=0;
    /* shortcut: same-action clicks in one poll coalesce; count events if burst shooting is added. */
    for(unsigned i=0;i<16;++i) {
        uint16_t action;int status=s->service->next_event(s->service->context,&action);
        if(status==MOSAICO_BUSY)break;
        if(status!=MOSAICO_OK){s->failed=true;break;}
        switch(action) {
        case UI_ACTION_CAMERA_SHUTTER:result|=MOSAICO_ACTION_SHUTTER;break;
        case UI_ACTION_CAMERA_FILTER_NEXT:case UI_ACTION_REVIEW_NEXT:result|=MOSAICO_ACTION_FILTER;break;
        case UI_ACTION_CAMERA_PREVIOUS:result|=MOSAICO_ACTION_REVIEW;break;
        case UI_ACTION_CAMERA_SHARE:result|=MOSAICO_ACTION_SHARE;break;
        case UI_ACTION_CAMERA_FACING:result|=MOSAICO_ACTION_FACING;break;
        case UI_ACTION_CAMERA_FLASH:result|=MOSAICO_ACTION_FLASH;break;
        case UI_ACTION_REVIEW_PREVIOUS:result|=MOSAICO_ACTION_PREVIOUS;break;
        case UI_ACTION_REVIEW_BACK:result|=MOSAICO_ACTION_REVIEW_BACK;break;
        case UI_ACTION_REVIEW_DELETE:result|=MOSAICO_ACTION_REVIEW_DELETE;break;
        case UI_ACTION_DELETE_CONFIRM:result|=MOSAICO_ACTION_DELETE_CONFIRM;break;
        case UI_ACTION_DELETE_CANCEL:result|=MOSAICO_ACTION_DELETE_CANCEL;break;
        default:break;
        }
    }
    return result;
}
static int camera(void *context,const mosaico_camera_view *v,uint32_t remaining)
{
    app_camera_ui_t *s=context;
    static const char *filters[]={"原色","","富士 CC","","","莱卡经典黑白"};
    static const char *messages[]={"准备拍照","照片已保存","空间不足","写入失败","相机不可用 请重试","传输未开启 请重试"};
    if(s->failed || !v || v->filter>=6 || v->message>=6)return MOSAICO_ERROR;
    if(s->screen==1 && remaining==s->remaining && same(v,&s->camera,sizeof(*v)))return MOSAICO_OK;
    UPDATE(text(s,UI_BIND_CAMERA_FILTER,filters[v->filter]));
    UPDATE(visible(s,UI_BIND_FLASH_ON,v->flash_enabled!=0));
    UPDATE(visible(s,UI_BIND_FLASH_OFF,v->flash_enabled==0));
    UPDATE(text(s,UI_BIND_CAMERA_STATUS,messages[v->message]));
    char *end=append(s->text,"预计可拍 ");end=number(end,remaining,1);append(end," 张");
    UPDATE(text(s,UI_BIND_CAMERA_CAPACITY,s->text));
    UPDATE(visible(s,UI_BIND_PHOTO_REVIEW,false));
    UPDATE(visible(s,UI_BIND_PHOTO_SHARE_PANEL,false));
    UPDATE(visible(s,UI_BIND_CAMERA_CONTROLS,true));
    UPDATE(visible(s,UI_BIND_VIDEO_VISIBLE,true));
    s->screen=1;s->remaining=remaining;copy(&s->camera,v,sizeof(*v));return MOSAICO_OK;
}
static void review_filename(app_camera_ui_t *s,uint32_t id)
{
    const mosaico_media_v1 *m=s->media;
    if (m->size>=offsetof(mosaico_media_v1,review_filename)+sizeof(m->review_filename) &&
        m->review_filename && m->review_filename(m->context,s->text,sizeof(s->text))==MOSAICO_OK) return;
    char *end=append(s->text,"IMG_");end=number(end,id,8);append(end,".jpg");
}
static int review(void *context,const mosaico_photo_review_view *v,uint32_t flags)
{
    app_camera_ui_t *s=context;
    if(s->failed || !v || v->state>MOSAICO_REVIEW_ERROR)return MOSAICO_ERROR;
    if(s->screen==2 && flags==s->review_flags && same(v,&s->review,sizeof(*v)))return MOSAICO_OK;
    char *end=number(s->text,v->index,1);end=append(end," / ");number(end,v->count,1);
    UPDATE(text(s,UI_BIND_REVIEW_COUNT,s->text));
    if(v->state==MOSAICO_REVIEW_READY) {
        review_filename(s,v->id);
    } else append(s->text,v->state==MOSAICO_REVIEW_EMPTY ? "暂无照片" : "照片读取失败");
    UPDATE(text(s,UI_BIND_REVIEW_STATUS,s->text));
    UPDATE(visible(s,UI_BIND_REVIEW_DELETE,(flags&CAMERA_REVIEW_CAN_DELETE) && v->id && v->count));
    UPDATE(visible(s,UI_BIND_DELETE_PROMPT,(flags&CAMERA_REVIEW_CONFIRM_DELETE)!=0));
    UPDATE(visible(s,UI_BIND_DELETE_FAILURE,(flags&CAMERA_REVIEW_DELETE_FAILED)!=0));
    if(flags&CAMERA_REVIEW_CONFIRM_DELETE) {
        review_filename(s,v->id);
        UPDATE(text(s,UI_BIND_DELETE_FILENAME,s->text));
    }
    UPDATE(visible(s,UI_BIND_REVIEW_BLANK,v->state!=MOSAICO_REVIEW_READY));
    UPDATE(visible(s,UI_BIND_CAMERA_CONTROLS,false));
    UPDATE(visible(s,UI_BIND_PHOTO_REVIEW,true));
    UPDATE(visible(s,UI_BIND_VIDEO_VISIBLE,true));
    s->screen=2;s->review_flags=flags;copy(&s->review,v,sizeof(*v));return MOSAICO_OK;
}
static int share(void *context,const mosaico_photo_share_view *v)
{
    app_camera_ui_t *s=context;
    static const char *states[]={"连接下方热点 再扫码","正在连接 请稍候","手机切回同一 Wi-Fi 再扫码","连接失败 可继续用热点下载"};
    if(s->failed || !v || v->state>=4)return MOSAICO_ERROR;
    if(s->screen==3 && same(v,&s->share,sizeof(*v)))return MOSAICO_OK;
    UPDATE(text(s,UI_BIND_SHARE_STATUS,states[v->state]));
    UPDATE(text(s,UI_BIND_SHARE_SSID,v->ssid));UPDATE(text(s,UI_BIND_SHARE_PASSWORD,v->password));
    UPDATE(text(s,UI_BIND_SHARE_ADDRESS,v->address));
    UPDATE(visible(s,UI_BIND_PHOTO_REVIEW,false));
    UPDATE(visible(s,UI_BIND_CAMERA_CONTROLS,true));
    UPDATE(visible(s,UI_BIND_PHOTO_SHARE_PANEL,true));
    UPDATE(visible(s,UI_BIND_VIDEO_VISIBLE,true));
    s->screen=3;copy(&s->share,v,sizeof(*v));return MOSAICO_OK;
}
void app_camera_ui_init(app_camera_ui_t *s,const mosaico_ui_v1 *service,const mosaico_media_v1 *media)
{
    s->service=service;s->media=media;s->screen=0;s->failed=false;
    s->output=(app_camera_output_t){.context=s,.actions=actions,.camera=camera,.review=review,.share=share};
}
