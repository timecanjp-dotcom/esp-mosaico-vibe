#include "app_store.h"
#include <assert.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
static const char *failure;
static unsigned writes;
static unsigned renames;
ssize_t __real_write(int fd,const void *bytes,size_t size);
int __real_fsync(int fd);
int __real_rename(const char *oldpath,const char *newpath);
ssize_t __wrap_write(int fd,const void *bytes,size_t size)
{
    if (!strcmp(failure,"write") || (!strcmp(failure,"partial") && writes++)) { errno=ENOSPC; return -1; }
    /* Force short writes to exercise the production write loop. */
    size_t limit=!strcmp(failure,"partial") ? 3 : 17;
    return __real_write(fd,bytes,size>limit ? limit : size);
}
int __wrap_fsync(int fd)
{
    if (!strcmp(failure,"sync")) { errno=EIO; return -1; }
    return __real_fsync(fd);
}
int __wrap_rename(const char *oldpath,const char *newpath)
{
    if (!strcmp(failure,"rename") || (!strcmp(failure,"second-rename") && renames++==1)) {
        errno=EIO; return -1;
    }
    return __real_rename(oldpath,newpath);
}
int main(int argc,char **argv)
{
    assert(argc==9);
    failure=argv[7];
    uint32_t version=(uint32_t)strtoul(argv[4],NULL,10);
    int result;
    if (!strcmp(argv[1],"install")) result=app_store_install(argv[2],argv[3],version,argv[5]);
    else if (!strcmp(argv[1],"install-prepared")) result=app_store_install_prepared(argv[2],argv[3],version,argv[5]);
    else if (!strcmp(argv[1],"activate")) result=app_store_activate(argv[2],argv[3],version);
    else {
        app_store_record_t *record=calloc(1,sizeof(*record));assert(record);
        result=app_store_read_active(argv[2],argv[3],record);
        if (result==APP_STORE_OK) assert(record->version==version);
        free(record);
    }
    assert(result==atoi(argv[6]));
    return 0;
}
