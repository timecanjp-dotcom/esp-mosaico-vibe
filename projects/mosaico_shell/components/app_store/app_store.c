#include "app_store.h"
#include "app_store_hash.h"
#include "app_store_internal.h"
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static uint32_t little_u32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}
static uint32_t crc32(const unsigned char *bytes,size_t size)
{
    uint32_t crc=0xffffffffu;
    for (size_t i=0;i<size;++i) {
        crc^=bytes[i];
        for (unsigned bit=0;bit<8;++bit) crc=(crc>>1) ^ (0xedb88320u & (0u-(crc&1u)));
    }
    return ~crc;
}
static bool valid_id(const char *id)
{
    if (!id || id[0]<'a' || id[0]>'z') return false;
    size_t i=0;
    for (;id[i] && i<49;++i) {
        char c=id[i];
        if (!(c>='a' && c<='z') && !(c>='0' && c<='9') && c!='_') return false;
    }
    return i<=48 && !id[i];
}
static int read_exact(const char *path,unsigned char *bytes,size_t size)
{
    FILE *file=fopen(path,"rb");
    if (!file) return errno==ENOENT ? APP_STORE_NOT_FOUND : APP_STORE_IO;
    bool read_ok=fread(bytes,1,size,file)==size && fgetc(file)==EOF && !ferror(file);
    int closed=fclose(file);
    return read_ok && closed==0 ? APP_STORE_OK : APP_STORE_INVALID;
}
int app_store_read_active(const char *root,const char *id,app_store_record_t *out)
{
    if (!root || !valid_id(id) || !out) return APP_STORE_INVALID;
    memset(out,0,sizeof(*out));
    int marker=snprintf(out->executable,sizeof(out->executable),"%s/%s/.uninstall",root,id);
    if (marker<0 || (size_t)marker>=sizeof(out->executable)) return APP_STORE_INVALID;
    struct stat info;
    if (stat(out->executable,&info)==0) return APP_STORE_NOT_FOUND;
    if (errno!=ENOENT) return APP_STORE_IO;
    int length=snprintf(out->executable,sizeof(out->executable),"%s/%s/active.bin",root,id);
    if (length<0 || (size_t)length>=sizeof(out->executable)) return APP_STORE_INVALID;
    unsigned char active[12];
    int result=read_exact(out->executable,active,sizeof(active));
    if (result!=APP_STORE_OK) return result;
    if (memcmp(active,"ACT2",4) || crc32(active,8)!=little_u32(active+8)) return APP_STORE_INVALID;
    uint32_t version=little_u32(active+4);
    if (!version) return APP_STORE_INVALID;
    return app_store_read_version(root,id,version,out);
}
int app_store_read_version(const char *root,const char *id,uint32_t version,app_store_record_t *out)
{
    if (!root || !valid_id(id) || !version || !out) return APP_STORE_INVALID;
    char *directory=malloc(APP_STORE_PATH_BYTES);
    if (!directory) return APP_STORE_IO;
    int length=snprintf(directory,APP_STORE_PATH_BYTES,"%s/%s/versions/%lu",root,id,(unsigned long)version);
    int result=APP_STORE_INVALID;
    if (length>=0 && length<APP_STORE_PATH_BYTES)
        result=app_store_validate_directory(directory,id,version,out);
    free(directory);
    return result;
}
int app_store_validate_directory(const char *directory,const char *id,uint32_t version,app_store_record_t *out)
{
    if (!directory || !valid_id(id) || !version || !out) return APP_STORE_INVALID;
    memset(out,0,sizeof(*out));
    int length=snprintf(out->executable,sizeof(out->executable),"%s/manifest.bin",directory);
    if (length<0 || (size_t)length>=sizeof(out->executable)) return APP_STORE_INVALID;
    int result;
    unsigned char manifest[112];
    result=read_exact(out->executable,manifest,sizeof(manifest));
    if (result!=APP_STORE_OK) return result==APP_STORE_NOT_FOUND ? APP_STORE_INVALID : result;
    if (memcmp(manifest,"MSAPP002",8) || little_u32(manifest+8)!=2
            || little_u32(manifest+12)!=version || little_u32(manifest+20)!=32
            || crc32(manifest,108)!=little_u32(manifest+108)
            || !memchr(manifest+56,0,49) || strcmp((const char *)manifest+56,id)) return APP_STORE_INVALID;
    uint32_t size=little_u32(manifest+16);
    if (size<52 || size>4u*1024u*1024u) return APP_STORE_INVALID;
    length=snprintf(out->executable,sizeof(out->executable),"%s/app.elf",directory);
    if (length<0 || (size_t)length>=sizeof(out->executable)) return APP_STORE_INVALID;
    unsigned char header[20];
    FILE *file=fopen(out->executable,"rb");
    if (!file) return APP_STORE_INVALID;
    bool header_ok=fread(header,1,sizeof(header),file)==sizeof(header);
    int closed=fclose(file);
    if (!header_ok || closed || memcmp(header,"\x7f" "ELF\x01\x01",6)
            || header[18]!=243 || header[19]!=0) return APP_STORE_INVALID;
    unsigned char digest[32];
    if (app_store_hash_file(out->executable,size,digest)!=0) return APP_STORE_IO;
    if (memcmp(digest,manifest+24,32)) return APP_STORE_INVALID;
    strcpy(out->app_id,id);out->version=version;
    return APP_STORE_OK;
}
