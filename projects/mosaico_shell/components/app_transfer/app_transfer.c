#include "app_transfer.h"
#include "app_store.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { MANIFEST_BYTES=112, ELF_LIMIT=4*1024*1024 };
struct app_transfer {
    char root[APP_STORE_PATH_BYTES];
    char incoming[APP_STORE_PATH_BYTES];
    char path[APP_STORE_PATH_BYTES];
    char id[49];
    uint32_t token, version, expected, received;
    int fd;
    bool receiving;
    app_store_record_t record;
};
static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
}
static void put32(uint8_t *p,uint32_t value)
{
    for (unsigned i=0;i<4;++i) p[i]=(uint8_t)(value>>(8*i));
}
static bool path_ok(int size) { return size>=0 && size<APP_STORE_PATH_BYTES; }
static bool valid_id(const uint8_t *id)
{
    if (id[0]<'a' || id[0]>'z') return false;
    size_t i=0;
    for (;i<49 && id[i];++i)
        if (!(id[i]>='a' && id[i]<='z') && !(id[i]>='0' && id[i]<='9') && id[i]!='_')
            return false;
    if (i>48) return false;
    /* Canonical padding also prevents ambiguous identities in request logs. */
    for (;i<49;++i) if (id[i]) return false;
    return true;
}
static int write_all(int fd,const uint8_t *bytes,size_t size)
{
    while (size) {
        ssize_t written=write(fd,bytes,size);
        if (written<0 && errno==EINTR) continue;
        if (written<=0) return APP_STORE_IO;
        bytes+=written; size-=(size_t)written;
    }
    return APP_STORE_OK;
}
static int close_upload(app_transfer_t *ctx,int result)
{
    if (ctx->fd>=0) {
        if (result==APP_STORE_OK && fsync(ctx->fd)!=0) result=APP_STORE_IO;
        if (close(ctx->fd)!=0) result=APP_STORE_IO;
        ctx->fd=-1;
    }
    ctx->receiving=false;
    return result;
}
app_transfer_t *app_transfer_create(const char *root)
{
    if (!root || strlen(root)>APP_STORE_PATH_BYTES-40) return NULL;
    app_transfer_t *ctx=calloc(1,sizeof(*ctx));
    if (ctx) { strcpy(ctx->root,root);ctx->fd=-1; }
    return ctx;
}
void app_transfer_destroy(app_transfer_t *ctx)
{
    if (ctx) { close_upload(ctx,APP_STORE_IO);free(ctx); }
}
bool app_transfer_receiving(const app_transfer_t *ctx) { return ctx && ctx->receiving; }
static bool valid_manifest(const uint8_t *m)
{
    uint32_t crc=0xffffffffu;
    for (unsigned i=0;i<108;++i) {
        crc^=m[i];
        for (unsigned b=0;b<8;++b) crc=(crc>>1)^(0xedb88320u & (0u-(crc&1u)));
    }
    return !memcmp(m,"MSAPP002",8) && get32(m+8)==2 && get32(m+12)
        && get32(m+16)>=52 && get32(m+16)<=ELF_LIMIT && get32(m+20)==32
        && valid_id(m+56) && !m[105] && !m[106] && !m[107] && ~crc==get32(m+108);
}
static int begin(app_transfer_t *ctx,const uint8_t *p,size_t size)
{
    if (size!=117 || !get32(p+1) || !valid_manifest(p+5)) return APP_STORE_INVALID;
    if (ctx->receiving) return APP_TRANSFER_BUSY;
    const uint8_t *manifest=p+5;
    if (!path_ok(snprintf(ctx->incoming,sizeof(ctx->incoming),"%s/.incoming-%08lx",
                         ctx->root,(unsigned long)get32(p+1)))) return APP_STORE_INVALID;
    /* Never reuse an interrupted upload, even after reboot. */
    if (mkdir(ctx->incoming,0700)!=0) return errno==EEXIST ? APP_STORE_EXISTS : APP_STORE_IO;
    if (!path_ok(snprintf(ctx->path,sizeof(ctx->path),"%s/manifest.bin",ctx->incoming)))
        return APP_STORE_INVALID;
    int fd=open(ctx->path,O_WRONLY|O_CREAT|O_EXCL,0600);
    if (fd<0) return APP_STORE_IO;
    int result=write_all(fd,manifest,MANIFEST_BYTES);
    if (result==APP_STORE_OK && fsync(fd)!=0) result=APP_STORE_IO;
    if (close(fd)!=0) result=APP_STORE_IO;
    if (result!=APP_STORE_OK) return result;
    if (!path_ok(snprintf(ctx->path,sizeof(ctx->path),"%s/app.elf",ctx->incoming)))
        return APP_STORE_INVALID;
    ctx->fd=open(ctx->path,O_WRONLY|O_CREAT|O_EXCL,0600);
    if (ctx->fd<0) return APP_STORE_IO;
    memcpy(ctx->id,manifest+56,49);
    ctx->token=get32(p+1);ctx->version=get32(manifest+12);
    ctx->expected=get32(manifest+16);ctx->received=0;ctx->receiving=true;
    return APP_STORE_OK;
}
static int execute(app_transfer_t *ctx,const uint8_t *p,size_t size)
{
    if (!p || !size || size>APP_TRANSFER_MAX_REQUEST) return APP_STORE_INVALID;
    switch (p[0]) {
    case 1: return begin(ctx,p,size);
    case 2:
        if (size<10 || size>521) return APP_STORE_INVALID;
        if (!ctx->receiving || get32(p+1)!=ctx->token) return APP_TRANSFER_STATE;
        if (get32(p+5)!=ctx->received || size-9>ctx->expected-ctx->received)
            return APP_STORE_INVALID;
        if (write_all(ctx->fd,p+9,size-9)!=APP_STORE_OK)
            return close_upload(ctx,APP_STORE_IO);
        ctx->received+=(uint32_t)(size-9);
        return APP_STORE_OK;
    case 3: {
        if (size!=5) return APP_STORE_INVALID;
        if (!ctx->receiving || get32(p+1)!=ctx->token) return APP_TRANSFER_STATE;
        if (ctx->received!=ctx->expected) return APP_STORE_INVALID;
        int result=close_upload(ctx,APP_STORE_OK);
        if (result!=APP_STORE_OK) return result;
        /* The source is private to this serialized owner. Store validates SHA,
         * exact length, metadata and architecture before immutable publication. */
        result=app_store_install(ctx->root,ctx->id,ctx->version,ctx->incoming);
        if (result==APP_STORE_OK) {
            /* Only a fully validated immutable publication permits removal of
             * this upload's disposable source. Failures leave diagnostic files;
             * they cannot invalidate the already published version. */
            if (!path_ok(snprintf(ctx->path,sizeof(ctx->path),"%s/app.elf",ctx->incoming)) ||
                unlink(ctx->path)!=0) return APP_STORE_IO;
            if (!path_ok(snprintf(ctx->path,sizeof(ctx->path),"%s/manifest.bin",ctx->incoming)) ||
                unlink(ctx->path)!=0 || rmdir(ctx->incoming)!=0) return APP_STORE_IO;
        }
        return result;
    }
    case 4:
    case 5:
        if (size!=(p[0]==4 ? 54u : 50u) || !valid_id(p+1)) return APP_STORE_INVALID;
        if (ctx->receiving) return APP_TRANSFER_BUSY;
        if (p[0]==4) {
            int result=app_store_activate(ctx->root,(const char *)p+1,get32(p+50));
            if (result!=APP_STORE_OK) return result;
        }
        { int result=app_store_read_active(ctx->root,(const char *)p+1,&ctx->record);
          if (result==APP_STORE_OK) ctx->version=ctx->record.version;
          return result; }
    case 6:
        if (size!=5) return APP_STORE_INVALID;
        if (!ctx->receiving || get32(p+1)!=ctx->token) return APP_TRANSFER_STATE;
        /* Explicitly release RAM/descriptor ownership; retain all incoming bytes. */
        return close_upload(ctx,APP_STORE_OK);
    case 7:
        if (size!=51 || !valid_id(p+1) || p[50]>1) return APP_STORE_INVALID;
        if (ctx->receiving) return APP_TRANSFER_BUSY;
        {
            int result=app_store_uninstall(ctx->root,(const char *)p+1,p[50]!=0);
            if (result==APP_STORE_OK) ctx->version=0;
            return result;
        }
    default: return APP_STORE_INVALID;
    }
}
void app_transfer_execute(app_transfer_t *ctx,const uint8_t *request,size_t size,uint8_t response[12])
{
    int result=ctx ? execute(ctx,request,size) : APP_STORE_INVALID;
    put32(response,(uint32_t)result);
    put32(response+4,ctx ? ctx->received : 0);
    put32(response+8,ctx ? ctx->version : 0);
}
