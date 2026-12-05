#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct platform_photo_thumbnail platform_photo_thumbnail_t;
platform_photo_thumbnail_t *platform_photo_thumbnail_create(void);
void platform_photo_thumbnail_destroy(platform_photo_thumbnail_t *);
/* Single HTTP task, output borrowed until the next make or destroy. */
size_t platform_photo_thumbnail_make(platform_photo_thumbnail_t *,int fd,size_t length,const uint8_t **out);
