#pragma once
#include <stddef.h>
#include <stdint.h>

#define MOSAICO_MEDIA_ABI 1u
enum { MOSAICO_ACTION_SHUTTER=1, MOSAICO_ACTION_FILTER=2,
       MOSAICO_ACTION_PREVIOUS=4, MOSAICO_ACTION_SHARE=8 };
enum { MOSAICO_CAMERA_READY, MOSAICO_CAMERA_SAVED, MOSAICO_CAMERA_NO_SPACE,
       MOSAICO_CAMERA_IO_ERROR, MOSAICO_CAMERA_UNAVAILABLE, MOSAICO_CAMERA_SHARE_ERROR };
typedef struct {
    uint32_t size, filter, saved_count, message;
} mosaico_camera_view;
enum { MOSAICO_SHARE_HOTSPOT, MOSAICO_SHARE_CONNECTING, MOSAICO_SHARE_LAN, MOSAICO_SHARE_FAILED };
typedef struct {
    uint32_t state;
    char url[96],ssid[33],password[17],address[48];
} mosaico_photo_share_view;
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
    int (*show_camera)(void *, const mosaico_camera_view *);
    int (*close)(void *);
    /* Optional tail; require offset+sizeof before use. Host retains all HTTP,
     * Wi-Fi and UI ownership. poll_share advances queued provisioning, no ELF
     * callback on workers. close_share joins HTTP and drains QR display leases.
     * Partial open failure must also be closed, retry BUSY before resuming. */
    int (*open_share)(void *);
    int (*poll_share)(void *);
    int (*close_share)(void *);
} mosaico_media_v1;
