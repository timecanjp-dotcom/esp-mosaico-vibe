#include "app_camera.h"
#include "mosaico_platform_v1.h"
enum { FRAME_INTERVAL_US=33333, FEEDBACK_US=1800000, FLASH_SETTLE_US=200000,
       FLASH_TIMEOUT_US=1000000, PHOTO_FILE_OVERHEAD=4096, MIN_FREE_BYTES=MOSAICO_PHOTO_JPEG_MAX+MOSAICO_PHOTO_STORAGE_RESERVE };
static int cancel_shutter(app_camera_t *a)
{
    a->shutter_pending=false;
    if(a->flash_lit) {
        if(a->media->set_flash(a->media->context,0)!=MOSAICO_OK)return MOSAICO_ERROR;
        a->flash_lit=false;
    }
    return MOSAICO_OK;
}
static int show(app_camera_t *a)
{
    /* shortcut: app_store has one foreground writer; refresh periodically if background writers are added. */
    if(a->space_dirty) {
        a->free_bytes=a->media->free_bytes(a->media->context);
        a->space_dirty=false;
    }
    uint32_t available=a->free_bytes,remaining=0;
    uint32_t bytes=a->last_photo_bytes ? a->last_photo_bytes : MOSAICO_PHOTO_JPEG_MAX;
    if (a->available && available>=MIN_FREE_BYTES) remaining=1+(available-MIN_FREE_BYTES)/(bytes+PHOTO_FILE_OVERHEAD);
    return a->output->camera(a->output->context,&a->view,remaining);
}
static unsigned change_filter(unsigned current,int direction)
{
    static const unsigned filters[]={MOSAICO_FILTER_ORIGINAL,
        MOSAICO_FILTER_FUJI_CC,MOSAICO_FILTER_LEICA_MONO};
    enum { COUNT=sizeof(filters)/sizeof(filters[0]) };
    for (unsigned i=0;i<COUNT;++i) if (filters[i]==current)
        return filters[(i+COUNT+direction)%COUNT];
    return MOSAICO_FILTER_ORIGINAL;
}
int app_camera_start(app_camera_t *a,const mosaico_media_v1 *media,const app_camera_output_t *output)
{
    if (!a || !media || !output || !output->camera || !output->actions || !output->review || !output->share) return MOSAICO_ERROR;
    a->media=media;a->output=output;a->last_photo_bytes=0;a->space_dirty=true;
    a->view.size=sizeof(mosaico_camera_view);a->view.filter=0;a->view.saved_count=0;
    a->view.message=MOSAICO_CAMERA_READY;a->next_frame_us=0;a->feedback_until_us=0;
    a->view.flash_enabled=0;a->flash_lit=false;a->flash_ready_us=0;a->flash_timeout_us=0;
    a->available=false;a->shutter_pending=false;a->file_open=false;a->sharing=false;a->share_starting=false;a->share_closing=false;
    a->reviewing=false;a->review_starting=false;a->review_closing=false;
    a->review_share_pending=false;
    a->review_delete_id=0;a->review_delete_failed=false;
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
    a->last_photo_bytes=(uint32_t)size;
    ++a->view.saved_count;
    return MOSAICO_CAMERA_SAVED;
}
int app_camera_poll(app_camera_t *a,uint32_t buttons,uint64_t now)
{
    const mosaico_media_v1 *m=a->media;
    uint32_t actions=m->actions(m->context)|a->output->actions(a->output->context);
    if(a->flash_lit && (now>=a->flash_timeout_us ||
       (actions&(MOSAICO_ACTION_REVIEW|MOSAICO_ACTION_SHARE|MOSAICO_ACTION_FACING|MOSAICO_ACTION_FLASH)))) {
        if(cancel_shutter(a)!=MOSAICO_OK)return MOSAICO_ERROR;
        a->view.message=MOSAICO_CAMERA_IO_ERROR;a->feedback_until_us=now+FEEDBACK_US;
    }
    if ((actions&MOSAICO_ACTION_REVIEW) && !a->sharing && !a->reviewing && !a->file_open
        && m->size>=offsetof(mosaico_media_v1,close_review)+sizeof(m->close_review)
        && m->open_review && m->poll_review && m->close_review) {
        a->shutter_pending=false;a->reviewing=true;a->review_starting=true;
        a->review_delete_id=0;a->review_delete_failed=false;
        a->review_view=(mosaico_photo_review_view){0};
    }
    if (a->reviewing) {
        bool can_delete=m->size>=offsetof(mosaico_media_v1,delete_review)+sizeof(m->delete_review) && m->delete_review;
        if(a->review_delete_id) {
            if(actions&(MOSAICO_ACTION_DELETE_CANCEL|MOSAICO_ACTION_REVIEW_BACK))a->review_delete_id=0;
            else if(actions&MOSAICO_ACTION_DELETE_CONFIRM) {
                int result=can_delete ? m->delete_review(m->context,a->review_delete_id) : MOSAICO_ERROR;
                a->review_delete_id=0;a->review_delete_failed=result!=MOSAICO_OK;
                if(result==MOSAICO_OK)a->space_dirty=true;
            }
            actions=0;
        } else if((actions&MOSAICO_ACTION_REVIEW_DELETE) && can_delete && a->review_view.id && a->review_view.count) {
            a->review_delete_id=a->review_view.id;a->review_delete_failed=false;actions=0;
        } else if(actions&(MOSAICO_ACTION_PREVIOUS|MOSAICO_ACTION_FILTER|MOSAICO_ACTION_SHUTTER))a->review_delete_failed=false;
        if((actions&MOSAICO_ACTION_SHARE) && m->size>=offsetof(mosaico_media_v1,close_share)+sizeof(m->close_share)
           && m->open_share && m->poll_share && m->close_share) {
            a->review_share_pending=true;a->review_closing=true;
        }
        if (actions&MOSAICO_ACTION_REVIEW_BACK) a->review_closing=true;
        if (a->review_closing) {
            if (m->close_review(m->context)!=MOSAICO_OK) return MOSAICO_OK;
            a->reviewing=false;a->review_starting=false;a->review_closing=false;
            if(a->review_share_pending) {
                a->review_share_pending=false;
                if(m->size>=offsetof(mosaico_media_v1,close_share)+sizeof(m->close_share)
                   && m->open_share && m->poll_share && m->close_share) {
                    a->sharing=true;a->share_starting=true;return MOSAICO_OK;
                }
            }
            a->next_frame_us=0;a->feedback_until_us=0;
            a->available=m->open_camera(m->context)==MOSAICO_OK;
            a->view.message=a->available ? MOSAICO_CAMERA_READY : MOSAICO_CAMERA_UNAVAILABLE;
            return show(a);
        }
        if (a->review_starting) {
            if (m->close(m->context)!=MOSAICO_OK) return MOSAICO_OK;
            a->available=false;a->review_starting=false;
            if (m->open_review(m->context)!=MOSAICO_OK) {
                a->review_closing=true;return MOSAICO_OK;
            }
            actions=0;
        }
        int direction=(actions&(MOSAICO_ACTION_PREVIOUS|MOSAICO_ACTION_SHUTTER)) ? -1
            : (actions&MOSAICO_ACTION_FILTER) ? 1 : 0;
        int reviewed=m->poll_review(m->context,direction);
        if (reviewed==MOSAICO_ERROR) a->review_closing=true;
        else if (reviewed==MOSAICO_OK && m->review_view(m->context,&a->review_view)==MOSAICO_OK) {
            uint32_t flags=(can_delete ? CAMERA_REVIEW_CAN_DELETE : 0)
                | (a->review_delete_id ? CAMERA_REVIEW_CONFIRM_DELETE : 0)
                | (a->review_delete_failed ? CAMERA_REVIEW_DELETE_FAILED : 0);
            return a->output->review(a->output->context,&a->review_view,flags);
        }
        return MOSAICO_OK;
    }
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
        if (shared==MOSAICO_OK && m->share_view(m->context,&a->share_view)==MOSAICO_OK)
            return a->output->share(a->output->context,&a->share_view);
        return MOSAICO_OK;
    }
    /* SINGLE_CLICK is a resolved gesture; DOUBLE_CLICK must never also shoot. */
    if (buttons&MOSAICO_INPUT_DOUBLE_CLICK) actions|=MOSAICO_ACTION_FILTER;
    else if (buttons&MOSAICO_INPUT_CLICK) actions|=MOSAICO_ACTION_SHUTTER;
    if(actions&MOSAICO_ACTION_FLASH) {
        if(m->size>=offsetof(mosaico_media_v1,set_flash)+sizeof(m->set_flash) && m->set_flash)
            a->view.flash_enabled=!a->view.flash_enabled;
        else a->view.message=MOSAICO_CAMERA_IO_ERROR;
    }
    if (actions&MOSAICO_ACTION_FACING) {
        if (m->size<offsetof(mosaico_media_v1,flip_camera)+sizeof(m->flip_camera)
            || !m->flip_camera || m->flip_camera(m->context)!=MOSAICO_OK) {
            a->view.message=MOSAICO_CAMERA_IO_ERROR;actions&=~MOSAICO_ACTION_SHUTTER;
        } else a->view.message=MOSAICO_CAMERA_READY;
        a->feedback_until_us=now+FEEDBACK_US;
    }
    if (actions&MOSAICO_ACTION_FILTER) a->view.filter=change_filter(a->view.filter,1);
    if (actions&MOSAICO_ACTION_PREVIOUS) a->view.filter=change_filter(a->view.filter,-1);
    if ((actions&MOSAICO_ACTION_SHUTTER) && !a->shutter_pending) {
        if (a->file_open) return show(a);
        if (!a->available) {
            a->available=m->open_camera(m->context)==MOSAICO_OK;
            a->view.message=a->available ? MOSAICO_CAMERA_READY : MOSAICO_CAMERA_UNAVAILABLE;
        }
        a->shutter_pending=a->available;
        if(a->shutter_pending && a->view.flash_enabled) {
            if(m->free_bytes(m->context)<MIN_FREE_BYTES) {
                a->shutter_pending=false;a->view.message=MOSAICO_CAMERA_NO_SPACE;
                a->space_dirty=true;a->feedback_until_us=now+FEEDBACK_US;
            } else if(m->set_flash(m->context,1)!=MOSAICO_OK) {
                /* A failed enable can still have changed the hardware. */
                a->flash_lit=true;
                if(cancel_shutter(a)!=MOSAICO_OK)return MOSAICO_ERROR;
                a->view.message=MOSAICO_CAMERA_IO_ERROR;
                a->feedback_until_us=now+FEEDBACK_US;
            } else {
                a->flash_lit=true;a->flash_ready_us=now+FLASH_SETTLE_US;
                a->flash_timeout_us=now+FLASH_TIMEOUT_US;
            }
        }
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
        if(cancel_shutter(a)!=MOSAICO_OK)return MOSAICO_ERROR;
        a->view.message=MOSAICO_CAMERA_IO_ERROR;
        return show(a);
    }
    app_camera_filter(pixels,CAMERA_PIXELS,a->view.filter);
    result=m->present_frame(m->context,pixels);
    /* Continue draining preview frames while the lamp/exposure settles. */
    if (a->shutter_pending && (!a->flash_lit || now>=a->flash_ready_us)) {
        int extinguished=cancel_shutter(a);
        if(extinguished!=MOSAICO_OK) {
            (void)m->return_frame(m->context,pixels);return MOSAICO_ERROR;
        }
        a->view.message=(uint32_t)capture(a,pixels);
        a->space_dirty=true;
        a->feedback_until_us=now+FEEDBACK_US;
    } else if (result!=MOSAICO_OK && result!=MOSAICO_BUSY)
        a->view.message=MOSAICO_CAMERA_IO_ERROR;
    if (m->return_frame(m->context,pixels)!=MOSAICO_OK) return MOSAICO_ERROR;
    return show(a);
}
int app_camera_stop(app_camera_t *a)
{
    if (!a || !a->media) return MOSAICO_OK;
    if(cancel_shutter(a)!=MOSAICO_OK)return MOSAICO_BUSY;
    if (a->reviewing) {
        if (a->media->close_review(a->media->context)!=MOSAICO_OK) return MOSAICO_BUSY;
        a->reviewing=false;a->review_starting=false;a->review_closing=false;
    }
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
