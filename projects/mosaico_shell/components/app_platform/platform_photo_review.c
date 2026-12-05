#ifdef MOSAICO_REVIEW_HOST_TEST
#include "photo_review_host_test_types.h"
#elif defined(MOSAICO_REVIEW_NATIVE)
#include "photo_review_native_types.h"
#else
#include "platform_internal.h"
#include "app_storage.h"
#include "photo_share.h"
#include "mosaico_interact_keys.h"
#include "esp_log.h"
#endif
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef ESP_PLATFORM
/* The device LittleFS has no symlinks and its VFS exports stat, not lstat. */
#define photo_stat stat
#else
#define photo_stat lstat
#endif

/* Foreground owner task only; no paths or callbacks are supplied by an ELF. */
struct platform_photo_review {
    uint8_t *bytes;
    size_t size;
    char directory[272],path[320];
    char filename[PHOTO_SHARE_FILENAME_BYTES];
    mosaico_photo_review_view view;
    bool selected,pending;
};

static int select_photo(platform_photo_review_t *s,int direction)
{
    DIR *dir=opendir(s->directory);
    if (!dir) {
        if (errno!=ENOENT) return MOSAICO_ERROR;
        s->view=(mosaico_photo_review_view){.state=MOSAICO_REVIEW_EMPTY};
        return MOSAICO_OK;
    }
    uint32_t chosen=0,count=0,less=0;bool present=false;int result=MOSAICO_OK;
    for (;;) {
        errno=0;struct dirent *entry=readdir(dir);
        if (!entry) {if (errno) result=MOSAICO_ERROR;break;}
        uint32_t id;
        if (!photo_share_entry_id(entry->d_name,&id) ||
            !photo_share_path(s->directory,id,s->path,sizeof(s->path))) continue;
        if (count==UINT32_MAX) {result=MOSAICO_ERROR;break;}
        ++count;if (id<s->view.id) ++less;if (id==s->view.id) present=true;
        if (!s->view.id) {if (id>chosen) chosen=id;}
        else if (direction<0 && id<s->view.id && id>chosen) chosen=id;
        else if (direction>0 && id>s->view.id && (!chosen || id<chosen)) chosen=id;
    }
    if (closedir(dir)!=0) result=MOSAICO_ERROR;
    if (result!=MOSAICO_OK) return result;
    uint32_t index=0;
    if (!s->view.id) index=count;
    else if (chosen) index=direction<0 ? less : less+(present ? 1u : 0u)+1u;
    else if (present) {chosen=s->view.id;index=less+1;}
    /* A removed current file is reported rather than showing stale pixels. */
    s->view=(mosaico_photo_review_view){.state=count ? MOSAICO_REVIEW_READY : MOSAICO_REVIEW_EMPTY,
        .id=chosen,.index=index,.count=count};
    return count && !chosen ? MOSAICO_ERROR : MOSAICO_OK;
}

static int read_photo(platform_photo_review_t *s)
{
    if (!photo_share_path(s->directory,s->view.id,s->path,sizeof(s->path))) return MOSAICO_ERROR;
    struct stat st;
    if (photo_stat(s->path,&st)!=0 || !S_ISREG(st.st_mode) || st.st_size<4
        || st.st_size>PLATFORM_MAX_BYTES) return MOSAICO_ERROR;
    FILE *file=fopen(s->path,"rb");if (!file) return MOSAICO_ERROR;
    s->size=(size_t)st.st_size;
    bool ok=fread(s->bytes,1,s->size,file)==s->size && fgetc(file)==EOF && !ferror(file);
    if (fclose(file)!=0) ok=false;
    if (ok) strcpy(s->filename,strrchr(s->path,'/')+1);
    return ok ? MOSAICO_OK : MOSAICO_ERROR;
}

int platform_photo_review_open(void *context)
{
    app_platform_t *p=context;
    if (p->closing || p->camera || p->photo_review || !p->foreground_id[0]) return MOSAICO_ERROR;
    platform_photo_review_t *s=calloc(1,sizeof(*s));if (!s) return MOSAICO_ERROR;
    p->photo_review=s;s->bytes=malloc(PLATFORM_MAX_BYTES);
    if (!s->bytes) return MOSAICO_ERROR;
    int length=snprintf(s->directory,sizeof(s->directory),"%s/%s/data",APP_STORAGE_ROOT,p->foreground_id);
    if (length<0 || (size_t)length>=sizeof(s->directory)) return MOSAICO_ERROR;
    struct stat st;
    if (photo_stat(s->directory,&st)==0) {if (!S_ISDIR(st.st_mode)) return MOSAICO_ERROR;}
    else if (errno!=ENOENT) return MOSAICO_ERROR;
    p->camera_keys_ready=false;p->camera_keys_retry_us=0;
    mosaico_interact_keys_set_active(true);
    return MOSAICO_OK;
}

int platform_photo_review_poll(void *context,int32_t direction)
{
    app_platform_t *p=context;platform_photo_review_t *s=p->photo_review;
    if (!s || !s->bytes || direction<-1 || direction>1) return MOSAICO_ERROR;
    if (!s->selected || direction) {
        int result=select_photo(s,direction);
        s->selected=true;s->pending=false;
        if (result!=MOSAICO_OK) s->view.state=MOSAICO_REVIEW_ERROR;
        else if (s->view.count) {
            if (read_photo(s)!=MOSAICO_OK) s->view.state=MOSAICO_REVIEW_ERROR;
            else s->pending=true;
        }

    }
    if (s->pending) {
        mosaico_image_timing timing;
        int result=platform_present_jpeg(p,s->bytes,s->size,&timing);
        if (result==MOSAICO_BUSY) return MOSAICO_BUSY;
        s->pending=false;
        if (result!=MOSAICO_OK) s->view.state=MOSAICO_REVIEW_ERROR;
    }
    return MOSAICO_OK;
}

int platform_photo_review_close(void *context)
{
    app_platform_t *p=context;platform_photo_review_t *s=p->photo_review;
    if (!s) return MOSAICO_OK;
    mosaico_interact_keys_set_active(false);
    if (platform_image_close(p)!=MOSAICO_OK)
        return MOSAICO_BUSY;
    free(s->bytes);free(s);p->photo_review=NULL;atomic_store(&p->app_actions,0);
    return MOSAICO_OK;
}

int platform_photo_review_view(void *context,mosaico_photo_review_view *out)
{
    app_platform_t *p=context;platform_photo_review_t *s=p->photo_review;
    if(!s || !out)return MOSAICO_ERROR;
    if(!s->selected || s->pending)return MOSAICO_BUSY;
    *out=s->view;return MOSAICO_OK;
}

int platform_photo_review_filename(void *context,char *out,size_t capacity)
{
    app_platform_t *p=context;platform_photo_review_t *s=p->photo_review;
    if (!s || !out || s->pending || !s->selected || s->view.state!=MOSAICO_REVIEW_READY ||
        strlen(s->filename)>=capacity) return MOSAICO_ERROR;
    strcpy(out,s->filename);
    return MOSAICO_OK;
}

int platform_photo_review_delete(void *context,uint32_t expected_id)
{
    app_platform_t *p=context;platform_photo_review_t *s=p->photo_review;
    if(!s || !s->selected || s->pending || !expected_id || s->view.id!=expected_id
        || !s->view.count || !s->view.index)return MOSAICO_ERROR;
    struct stat st;
    if(!photo_share_path(s->directory,expected_id,s->path,sizeof(s->path)) ||
        strcmp(strrchr(s->path,'/')+1,s->filename) || photo_stat(s->path,&st)!=0
        || !S_ISREG(st.st_mode) || unlink(s->path)!=0)return MOSAICO_ERROR;
    if (!photo_share_name(s->filename,NULL)) {
        *strrchr(s->path,'/')=0;
        (void)rmdir(s->path);
    }
    s->selected=false;s->pending=false;s->size=0;
    s->view=(mosaico_photo_review_view){.state=MOSAICO_REVIEW_EMPTY};
    return MOSAICO_OK;
}
