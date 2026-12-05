#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
typedef struct photo_share photo_share_t;
typedef struct { char ssid[33],password[65]; } photo_share_wifi_t;
/* One HTTP task calls handle. send(NULL,0) completes chunked output.
 * Headers precede body; callbacks are resident host code, never ELF callbacks. */
typedef struct {
    void *context;
    int (*headers)(void *,unsigned,const char *type,const char *disposition);
    int (*send)(void *,const void *,size_t);
    int (*join_wifi)(void *,const photo_share_wifi_t *);
    /* File positioned at offset zero. Callback owns the response, not the file. */
    int (*thumbnail)(void *,int fd,size_t length);
} photo_share_response_t;
photo_share_t *photo_share_create(const char *directory,const char *token);
void photo_share_destroy(photo_share_t *);
int photo_share_handle(photo_share_t *,const char *method,const char *uri,
                       const char *body,size_t length,const photo_share_response_t *);
bool photo_share_name(const char *,uint32_t *);
enum { PHOTO_SHARE_FILENAME_BYTES=27 };
/* The directory form reserves the same numeric ID for a timestamped file. */
bool photo_share_entry_id(const char *,uint32_t *);
bool photo_share_path(const char *directory,uint32_t id,char *path,size_t capacity);
/* Caller owns the album writer. A NULL timestamp uses the legacy filename. */
bool photo_share_next(const char *directory,const char *timestamp,uint32_t *id,
                      char filename[PHOTO_SHARE_FILENAME_BYTES]);
/* RGB565 480x480, QR + four-module quiet zone within y=104..350. */
bool photo_share_qr(uint16_t *pixels,const char *url);
/* RGB565 square image, including the four-module quiet zone. */
bool photo_share_qr_square(uint16_t *pixels,unsigned edge,const char *text);
