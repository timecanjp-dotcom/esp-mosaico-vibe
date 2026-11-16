#include "app_camera.h"
#include "mosaico_platform_v1.h"
enum { FRAME_INTERVAL_US=100000, FEEDBACK_US=1800000, MIN_FREE_BYTES=786432 };
static int show(app_camera_t *a) { return a->media->show_camera(a->media->context,&a->view); }
int app_camera_start(app_camera_t *a,const mosaico_media_v1 *media)
{
    if (!a || !media) return MOSAICO_ERROR;
    a->media=media;
    a->view.size=sizeof(mosaico_camera_view);a->view.filter=0;a->view.saved_count=0;
    a->view.message=MOSAICO_CAMERA_READY;a->next_frame_us=0;a->feedback_until_us=0;
    a->available=false;a->shutter_pending=false;a->file_open=false;a->sharing=false;a->share_starting=false;a->share_closing=false;
    a->available=media->open_camera(media->context)==MOSAICO_OK;
    if (!a->available) a->view.message=MOSAICO_CAMERA_UNAVAILABLE;
    return show(a);
}
static int capture(app_camera_t *a,const uint16_t *pixels)
{
    const mosaico_media_v1 *m=a->media;
    const uint8_t *jpeg=NULL;size_t size=0;
    if (m->free_bytes(m->context)<MIN_FREE_BYTES) return MOSAICO_CAMERA_NO_SPACE;
    if (m->encode_frame(m->context,pixels,&jpeg,&size)!=MOSAICO_OK || !jpeg || size<4)
        return MOSAICO_CAMERA_IO_ERROR;
    if (m->begin_file(m->context)!=MOSAICO_OK) return MOSAICO_CAMERA_IO_ERROR;
    a->file_open=true;
    int written=m->write_file(m->context,jpeg,size);
    int result=m->finish_file(m->context,written==MOSAICO_OK);
    if (result!=MOSAICO_OK) return MOSAICO_CAMERA_IO_ERROR;
    a->file_open=false;
    if (written!=MOSAICO_OK) return MOSAICO_CAMERA_IO_ERROR;
    ++a->view.saved_count;
    return MOSAICO_CAMERA_SAVED;
}
int app_camera_poll(app_camera_t *a,uint32_t buttons,uint64_t now)
{
    const mosaico_media_v1 *m=a->media;
    uint32_t actions=m->actions(m->context);
    if (actions&MOSAICO_ACTION_SHARE) {
        a->shutter_pending=false;
        if (a->sharing) a->share_closing=true;
        else if (!a->file_open && m->size>=offsetof(mosaico_media_v1,close_share)+sizeof(m->close_share)
                && m->open_share && m->poll_share && m->close_share) {
            a->sharing=true;a->share_starting=true;
        } else a->view.message=MOSAICO_CAMERA_SHARE_ERROR;
    }
    if (a->share_closing) {
        if (m->close_share(m->context)!=MOSAICO_OK) return MOSAICO_OK;
        a->sharing=false;a->share_starting=false;a->share_closing=false;a->next_frame_us=0;
        a->available=m->open_camera(m->context)==MOSAICO_OK;
        if (!a->available) a->view.message=MOSAICO_CAMERA_UNAVAILABLE;
        return show(a);
    }
    if (a->sharing) {
        if (a->share_starting) {
            /* Release the sensor/JPEG/display before Wi-Fi takes memory. */
            if (m->close(m->context)!=MOSAICO_OK) return MOSAICO_OK;
            a->available=false;a->share_starting=false;
            if (m->open_share(m->context)!=MOSAICO_OK) {
                a->share_closing=true;a->view.message=MOSAICO_CAMERA_SHARE_ERROR;
                return MOSAICO_OK;
            }
        }
        int shared=m->poll_share(m->context);
        if (shared==MOSAICO_ERROR) {
            a->share_closing=true;a->view.message=MOSAICO_CAMERA_SHARE_ERROR;
        }
        return MOSAICO_OK;
    }
    /* SINGLE_CLICK is a resolved gesture; DOUBLE_CLICK must never also shoot. */
    if (buttons&MOSAICO_INPUT_DOUBLE_CLICK) actions|=MOSAICO_ACTION_FILTER;
    else if (buttons&MOSAICO_INPUT_CLICK) actions|=MOSAICO_ACTION_SHUTTER;
    if (actions&MOSAICO_ACTION_FILTER) a->view.filter=(a->view.filter+1)%CAMERA_FILTERS;
    if (actions&MOSAICO_ACTION_PREVIOUS) a->view.filter=(a->view.filter+CAMERA_FILTERS-1)%CAMERA_FILTERS;
    if (actions&MOSAICO_ACTION_SHUTTER) {
        if (a->file_open) return show(a);
        if (!a->available) {
            a->available=m->open_camera(m->context)==MOSAICO_OK;
            a->view.message=a->available ? MOSAICO_CAMERA_READY : MOSAICO_CAMERA_UNAVAILABLE;
        }
        a->shutter_pending=a->available;
    }
    if (a->feedback_until_us && now>=a->feedback_until_us && a->available) {
        a->feedback_until_us=0;a->view.message=MOSAICO_CAMERA_READY;
    }
    if (!a->available || now<a->next_frame_us) return show(a);
    a->next_frame_us=now+FRAME_INTERVAL_US;
    uint16_t *pixels=NULL;
    int result=m->take_frame(m->context,&pixels);
    if (result==MOSAICO_BUSY) return show(a);
    if (result!=MOSAICO_OK || !pixels) {
        a->view.message=MOSAICO_CAMERA_IO_ERROR;
        return show(a);
    }
    app_camera_filter(pixels,CAMERA_PIXELS,a->view.filter);
    result=m->present_frame(m->context,pixels);
    if (a->shutter_pending) {
        a->shutter_pending=false;
        a->view.message=(uint32_t)capture(a,pixels);
        a->feedback_until_us=now+FEEDBACK_US;
    } else if (result!=MOSAICO_OK && result!=MOSAICO_BUSY)
        a->view.message=MOSAICO_CAMERA_IO_ERROR;
    if (m->return_frame(m->context,pixels)!=MOSAICO_OK) return MOSAICO_ERROR;
    return show(a);
}
int app_camera_stop(app_camera_t *a)
{
    if (!a || !a->media) return MOSAICO_OK;
    a->shutter_pending=false;
    if (a->sharing || a->share_closing) {
        if (a->media->close_share(a->media->context)!=MOSAICO_OK) return MOSAICO_BUSY;
        a->sharing=false;a->share_starting=false;a->share_closing=false;
    }
    if (a->file_open) {
        if (a->media->finish_file(a->media->context,0)!=MOSAICO_OK) return MOSAICO_BUSY;
        a->file_open=false;
    }
    int result=a->media->close(a->media->context);
    if (result==MOSAICO_OK) a->available=false;
    return result;
}
