#pragma once
#include "camera_host_test_types.h"
#include "mosaico_platform_v1.h"
#include "photo_share.h"
typedef struct platform_photo_review platform_photo_review_t;
enum { PLATFORM_MAX_BYTES=262144 };
int platform_present_jpeg(void *,const uint8_t *,size_t,mosaico_image_timing *);
int platform_photo_review_open(void *);
int platform_photo_review_poll(void *,int32_t);
int platform_photo_review_close(void *);
int platform_photo_review_delete(void *,uint32_t);
int platform_photo_review_filename(void *,char *,size_t);
