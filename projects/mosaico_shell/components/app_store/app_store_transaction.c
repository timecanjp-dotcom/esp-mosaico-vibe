/* One owner serializes transactions with catalog lookup and ELF loading. */
#include "app_store.h"
#include "app_store_internal.h"
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { COPY_BYTES=4096, MAX_ELF_BYTES=4*1024*1024, MANIFEST_BYTES=112 };
typedef struct {
    app_store_record_t record;
    char destination[APP_STORE_PATH_BYTES];
    char staging[APP_STORE_PATH_BYTES];
    char input[APP_STORE_PATH_BYTES];
    char output[APP_STORE_PATH_BYTES];
    unsigned char buffer[COPY_BYTES];
} transaction_t;

static bool path_ok(int length)
{
    return length>=0 && length<APP_STORE_PATH_BYTES;
}
static int ensure_directory(const char *path)
{
    if (mkdir(path,0700)==0) return APP_STORE_OK;
    if (errno!=EEXIST) return APP_STORE_IO;
    struct stat info;
    return stat(path,&info)==0 && S_ISDIR(info.st_mode) ? APP_STORE_OK : APP_STORE_IO;
}
static int absent(const char *path)
{
    struct stat info;
    if (stat(path,&info)==0) return APP_STORE_EXISTS;
    return errno==ENOENT ? APP_STORE_OK : APP_STORE_IO;
}
static int write_all(int fd,const unsigned char *bytes,size_t size)
{
    while (size) {
        ssize_t count=write(fd,bytes,size);
        if (count<0 && errno==EINTR) continue;
        if (count<=0) return APP_STORE_IO;
        bytes+=count;
        size-=(size_t)count;
    }
    return APP_STORE_OK;
}
static int sync_close(int fd,int result)
{
    if (result==APP_STORE_OK && fsync(fd)!=0) result=APP_STORE_IO;
    if (close(fd)!=0) result=APP_STORE_IO;
    return result;
}
static int copy_file(transaction_t *txn,const char *source,const char *name,size_t limit)
{
    if (!path_ok(snprintf(txn->input,sizeof(txn->input),"%s/%s",source,name)) ||
        !path_ok(snprintf(txn->output,sizeof(txn->output),"%s/%s",txn->staging,name)))
        return APP_STORE_INVALID;
    int input=open(txn->input,O_RDONLY);
    if (input<0) return APP_STORE_IO;
    int output=open(txn->output,O_WRONLY|O_CREAT|O_EXCL,0600);
    if (output<0) { close(input); return APP_STORE_IO; }
    int result=APP_STORE_OK;
    size_t total=0;
    for (;;) {
        ssize_t count=read(input,txn->buffer,sizeof(txn->buffer));
        if (count<0 && errno==EINTR) continue;
        if (count<0) { result=APP_STORE_IO; break; }
        if (!count) break;
        if ((size_t)count>limit-total) { result=APP_STORE_INVALID; break; }
        total+=(size_t)count;
        result=write_all(output,txn->buffer,(size_t)count);
        if (result!=APP_STORE_OK) break;
    }
    if (close(input)!=0) result=APP_STORE_IO;
    return sync_close(output,result);
}
static int install_version(const char *root,const char *id,uint32_t version,
                           const char *source,bool move_source)
{
    if (!root || !source) return APP_STORE_INVALID;
    transaction_t *txn=calloc(1,sizeof(*txn));
    if (!txn) return APP_STORE_IO;
    int result=app_store_validate_directory(source,id,version,&txn->record);
    if (result!=APP_STORE_OK) goto done;
    if (!path_ok(snprintf(txn->output,sizeof(txn->output),"%s/%s/.uninstall",root,id))) {
        result=APP_STORE_INVALID;goto done;
    }
    result=absent(txn->output);
    if (result!=APP_STORE_OK) goto done;
    if (!path_ok(snprintf(txn->destination,sizeof(txn->destination),"%s/%s/versions/%lu",root,id,(unsigned long)version)) ||
        !path_ok(snprintf(txn->staging,sizeof(txn->staging),"%s/%s/versions/.%lu.pending",root,id,(unsigned long)version))) {
        result=APP_STORE_INVALID; goto done;
    }
    result=absent(txn->destination);
    if (result!=APP_STORE_OK) goto done;
    if (!path_ok(snprintf(txn->output,sizeof(txn->output),"%s/%s",root,id))) {
        result=APP_STORE_INVALID; goto done;
    }
    result=ensure_directory(txn->output);
    if (result!=APP_STORE_OK) goto done;
    if (!path_ok(snprintf(txn->output,sizeof(txn->output),"%s/%s/versions",root,id))) {
        result=APP_STORE_INVALID; goto done;
    }
    result=ensure_directory(txn->output);
    if (result!=APP_STORE_OK) goto done;
    if (move_source) {
        result=absent(txn->staging);
        if (result!=APP_STORE_OK) goto done;
        if (rename(source,txn->staging)!=0) { result=APP_STORE_IO; goto done; }
    } else {
        if (mkdir(txn->staging,0700)!=0) {
            result=errno==EEXIST ? APP_STORE_EXISTS : APP_STORE_IO; goto done;
        }
        result=copy_file(txn,source,"app.elf",MAX_ELF_BYTES);
        if (result!=APP_STORE_OK) goto done;
        result=copy_file(txn,source,"manifest.bin",MANIFEST_BYTES);
        if (result!=APP_STORE_OK) goto done;
        result=app_store_validate_directory(txn->staging,id,version,&txn->record);
        if (result!=APP_STORE_OK) goto done;
    }
    /* All handles are closed before LittleFS directory rename. Never replace
     * a published version; the single owner excludes a check/rename race. */
    result=absent(txn->destination);
    if (result==APP_STORE_OK && rename(txn->staging,txn->destination)!=0) result=APP_STORE_IO;
done:
    free(txn);
    return result;
}
int app_store_install(const char *root,const char *id,uint32_t version,const char *source)
{
    return install_version(root,id,version,source,false);
}
int app_store_install_prepared(const char *root,const char *id,uint32_t version,const char *source)
{
    return install_version(root,id,version,source,true);
}
static void put_u32(unsigned char *out,uint32_t value)
{
    for (unsigned i=0;i<4;++i) out[i]=(unsigned char)(value>>(8*i));
}
int app_store_activate(const char *root,const char *id,uint32_t version)
{
    transaction_t *txn=calloc(1,sizeof(*txn));
    if (!txn) return APP_STORE_IO;
    int result=app_store_read_version(root,id,version,&txn->record);
    if (result!=APP_STORE_OK) goto done;
    if (!path_ok(snprintf(txn->output,sizeof(txn->output),"%s/%s/.uninstall",root,id))) {
        result=APP_STORE_INVALID;goto done;
    }
    result=absent(txn->output);
    if (result!=APP_STORE_OK) goto done;
    if (!path_ok(snprintf(txn->staging,sizeof(txn->staging),"%s/%s/active.pending",root,id)) ||
        !path_ok(snprintf(txn->destination,sizeof(txn->destination),"%s/%s/active.bin",root,id))) {
        result=APP_STORE_INVALID; goto done;
    }
    unsigned char active[12];
    memcpy(active,"ACT2",4); put_u32(active+4,version);
    uint32_t crc=0xffffffffu;
    for (unsigned i=0;i<8;++i) {
        crc^=active[i];
        for (unsigned bit=0;bit<8;++bit) crc=(crc>>1)^(0xedb88320u & (0u-(crc&1u)));
    }
    put_u32(active+8,~crc);
    int fd=open(txn->staging,O_WRONLY|O_CREAT|O_EXCL,0600);
    if (fd<0) { result=errno==EEXIST ? APP_STORE_EXISTS : APP_STORE_IO; goto done; }
    result=sync_close(fd,write_all(fd,active,sizeof(active)));
    if (result==APP_STORE_OK && rename(txn->staging,txn->destination)!=0) result=APP_STORE_IO;
done:
    free(txn);
    return result;
}
