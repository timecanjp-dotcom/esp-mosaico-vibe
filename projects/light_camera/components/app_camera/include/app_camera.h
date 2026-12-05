#pragma once
#include "mosaico_media_v1.h"
#include "mosaico_app_v2.h"
#include <stdbool.h>
/* CAMERA_FILTERS is the stable ID limit; the current menu has three choices. */
enum { CAMERA_EDGE=480, CAMERA_PIXELS=480*480, CAMERA_FILTERS=MOSAICO_FILTER_COUNT };
enum { CAMERA_REVIEW_CAN_DELETE=1, CAMERA_REVIEW_CONFIRM_DELETE=2, CAMERA_REVIEW_DELETE_FAILED=4 };
typedef struct {
    void *context;
    uint32_t (*actions)(void *);
    int (*camera)(void *,const mosaico_camera_view *,uint32_t remaining);
    int (*review)(void *,const mosaico_photo_review_view *,uint32_t flags);
    int (*share)(void *,const mosaico_photo_share_view *);
} app_camera_output_t;
typedef struct {
    const mosaico_media_v1 *media;
    const app_camera_output_t *output;
    mosaico_photo_review_view review_view;
    mosaico_photo_share_view share_view;
    uint32_t last_photo_bytes,free_bytes;
    bool space_dirty;
    mosaico_camera_view view;
    uint64_t next_frame_us, feedback_until_us;
    uint64_t flash_ready_us,flash_timeout_us;
    bool flash_lit;
    bool available, shutter_pending, file_open, sharing, share_starting, share_closing;
    bool reviewing,review_starting,review_closing,review_share_pending;
    uint32_t review_delete_id;
    bool review_delete_failed;
} app_camera_t;
void app_camera_filter(uint16_t *pixels, size_t count, unsigned filter);
int app_camera_start(app_camera_t *, const mosaico_media_v1 *,const app_camera_output_t *);
int app_camera_poll(app_camera_t *, uint32_t button_events, uint64_t now_us);
int app_camera_stop(app_camera_t *);
