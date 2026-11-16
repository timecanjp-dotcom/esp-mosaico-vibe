#pragma once
#include <stddef.h>
#include <stdint.h>

#define MOSAICO_MEDIA_ABI 1u
enum { MOSAICO_ACTION_SHUTTER=1, MOSAICO_ACTION_FILTER=2,
       MOSAICO_ACTION_PREVIOUS=4 };
enum { MOSAICO_CAMERA_READY, MOSAICO_CAMERA_SAVED, MOSAICO_CAMERA_NO_SPACE,
       MOSAICO_CAMERA_IO_ERROR, MOSAICO_CAMERA_UNAVAILABLE };
typedef struct {
    uint32_t size, filter, saved_count, message;
} mosaico_camera_view;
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
} mosaico_media_v1;
