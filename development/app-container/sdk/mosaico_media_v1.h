#pragma once
#include <stddef.h>
#include <stdint.h>

#define MOSAICO_MEDIA_ABI 1u
enum { MOSAICO_PHOTO_JPEG_MAX=262144,MOSAICO_PHOTO_STORAGE_RESERVE=524288 };
enum { MOSAICO_ACTION_SHUTTER=1, MOSAICO_ACTION_FILTER=2,
       MOSAICO_ACTION_PREVIOUS=4, MOSAICO_ACTION_SHARE=8,
       MOSAICO_ACTION_REVIEW=16, MOSAICO_ACTION_REVIEW_BACK=32, MOSAICO_ACTION_FACING=64,
       MOSAICO_ACTION_FLASH=128, MOSAICO_ACTION_REVIEW_DELETE=256,
       MOSAICO_ACTION_DELETE_CONFIRM=512, MOSAICO_ACTION_DELETE_CANCEL=1024 };
/* IDs 1/3/4 remain reserved; current choices omit ordinary mono/cool/vintage. */
enum { MOSAICO_FILTER_ORIGINAL, MOSAICO_FILTER_MONO, MOSAICO_FILTER_FUJI_CC,
       MOSAICO_FILTER_COOL, MOSAICO_FILTER_VINTAGE, MOSAICO_FILTER_LEICA_MONO,
       MOSAICO_FILTER_COUNT };
enum { MOSAICO_CAMERA_READY, MOSAICO_CAMERA_SAVED, MOSAICO_CAMERA_NO_SPACE,
       MOSAICO_CAMERA_IO_ERROR, MOSAICO_CAMERA_UNAVAILABLE, MOSAICO_CAMERA_SHARE_ERROR };
typedef struct {
    uint32_t size, filter, saved_count, message;
    uint32_t flash_enabled;
} mosaico_camera_view;
enum { MOSAICO_SHARE_HOTSPOT, MOSAICO_SHARE_CONNECTING, MOSAICO_SHARE_LAN, MOSAICO_SHARE_FAILED };
typedef struct {
    uint32_t state;
    char url[96],ssid[33],password[17],address[48];
} mosaico_photo_share_view;
enum { MOSAICO_REVIEW_READY, MOSAICO_REVIEW_EMPTY, MOSAICO_REVIEW_ERROR };
typedef struct {
    uint32_t state, id, index, count;
} mosaico_photo_review_view;
/* Versioned optional service. All calls on the foreground owner task. No ELF
 * callbacks are retained. RGB565 is native little endian, exactly 480x480.
 * take_frame leases one mutable host buffer; return_frame ends the lease.
 * present_frame copies before returning; encode_frame borrows JPEG bytes until
 * the next encode/close. write copies synchronously. One file, scoped by the
 * container to the selected app, is open at a time. finish publishes by rename;
 * abort leaves a .part file for diagnosis. No arbitrary paths or raw NAND I/O.
 * BUSY from take_frame means no frame yet; close is retryable while draining. */
typedef struct mosaico_media_v1 {
    uint32_t abi, size;
    void *context;
    int (*open_camera)(void *);
    int (*take_frame)(void *, uint16_t **pixels);
    int (*return_frame)(void *, const uint16_t *pixels);
    int (*present_frame)(void *, const uint16_t *pixels);
    int (*encode_frame)(void *, const uint16_t *pixels, const uint8_t **jpeg, size_t *size);
    int (*begin_file)(void *);
    int (*write_file)(void *, const void *bytes, size_t size);
    int (*finish_file)(void *, uint32_t publish);
    uint32_t (*free_bytes)(void *);
    uint32_t (*actions)(void *);
    /* Legacy resident camera UI; NULL on hosts with independent App scenes. */
    int (*show_camera)(void *, const mosaico_camera_view *);
    int (*close)(void *);
    /* Optional tail; require offset+sizeof before use. Host retains all HTTP,
     * Wi-Fi and display-buffer ownership. poll_share advances queued provisioning, no ELF
     * callback on workers. close_share joins HTTP and drains QR display leases.
     * Partial open failure must also be closed, retry BUSY before resuming. */
    int (*open_share)(void *);
    int (*poll_share)(void *);
    int (*close_share)(void *);
    /* Optional tail: supported camera filter indices are [0, camera_filter_count). */
    uint32_t camera_filter_count;
    /* Optional tail: read-only gallery scoped to the foreground App's data.
     * Close camera first. poll_review direction is -1/0/+1 (older/retry/newer);
     * opening selects latest. BUSY preserves pending selection for a retry.
     * close_review must drain display leases before camera can reopen. */
    int (*open_review)(void *);
    int (*poll_review)(void *,int32_t direction);
    int (*close_review)(void *);
    /* Optional tail: persist/toggle physical camera facing; owner task, no leased frame. */
    int (*flip_camera)(void *);
    /* Data snapshots only; the independent App owns all view rendering. */
    int (*share_view)(void *,mosaico_photo_share_view *);
    int (*review_view)(void *,mosaico_photo_review_view *);
    /* Optional tail: owner task only. Enable only around a still capture;
     * drain preview frames before capture. close always forces the LED off. */
    int (*set_flash)(void *,uint32_t enabled);
    /* Optional tail: delete only the selected foreground App photo after UI
     * confirmation. expected_id must still match; no arbitrary path is accepted.
     * Success invalidates the selection; poll_review selects the latest remainder. */
    int (*delete_review)(void *,uint32_t expected_id);
    /* Optional tail: actual filename for the current review selection. */
    int (*review_filename)(void *,char *out,size_t capacity);
} mosaico_media_v1;
