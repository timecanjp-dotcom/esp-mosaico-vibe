#include "app_store.h"
#include "app_store_fs.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool valid_id(const char *id)
{
    if (!id || id[0]<'a' || id[0]>'z') return false;
    size_t n=0;
    for (;n<49 && id[n];++n)
        if (!(id[n]>='a' && id[n]<='z') && !(id[n]>='0' && id[n]<='9') && id[n]!='_') return false;
    return n<=48 && !id[n];
}
/* LittleFS has no symlinks; lstat also prevents host tools/tests from traversing
 * a link if packages are prepared on a filesystem which does support them. */
static int remove_tree(const char *path,unsigned depth)
{
    if (depth>8) return APP_STORE_INVALID;
    struct stat info;
    if (app_store_path_stat(path,&info)!=0) return errno==ENOENT ? APP_STORE_OK : APP_STORE_IO;
    if (!S_ISDIR(info.st_mode)) return unlink(path)==0 ? APP_STORE_OK : APP_STORE_IO;
    DIR *dir=opendir(path);
    if (!dir) return APP_STORE_IO;
    char *child=malloc(APP_STORE_PATH_BYTES);
    int result=child ? APP_STORE_OK : APP_STORE_IO;
    while (result==APP_STORE_OK) {
        errno=0;
        struct dirent *item=readdir(dir);
        if (!item) { if(errno)result=APP_STORE_IO;break; }
        if (!strcmp(item->d_name,".") || !strcmp(item->d_name,"..")) continue;
        int size=snprintf(child,APP_STORE_PATH_BYTES,"%s/%s",path,item->d_name);
        result=size>=0 && size<APP_STORE_PATH_BYTES ? remove_tree(child,depth+1) : APP_STORE_INVALID;
    }
    free(child);
    if (closedir(dir)!=0) result=APP_STORE_IO;
    if (result==APP_STORE_OK && rmdir(path)!=0) result=APP_STORE_IO;
    return result;
}
int app_store_uninstall(const char *root,const char *id,bool erase_data)
{
    if (!root || !valid_id(id)) return APP_STORE_INVALID;
    /* Heap paths keep recursive cleanup within the manager's stack budget. */
    char *path=malloc(APP_STORE_PATH_BYTES),*marker=malloc(APP_STORE_PATH_BYTES);
    int result=APP_STORE_IO;
    if (!path || !marker) goto done;
    int parent=snprintf(path,APP_STORE_PATH_BYTES,"%s/%s",root,id);
    if (parent<0 || parent>=APP_STORE_PATH_BYTES) { result=APP_STORE_INVALID;goto done; }
    struct stat info;
    if (app_store_path_stat(path,&info)!=0) { result=errno==ENOENT ? APP_STORE_NOT_FOUND : APP_STORE_IO;goto done; }
    if (!S_ISDIR(info.st_mode)) { result=APP_STORE_INVALID;goto done; }
    int size=snprintf(marker,APP_STORE_PATH_BYTES,"%s/%s/.uninstall",root,id);
    if (size<0 || size>=APP_STORE_PATH_BYTES) { result=APP_STORE_INVALID;goto done; }
    int fd=open(marker,O_WRONLY|O_CREAT|O_EXCL,0600);
    unsigned char policy=erase_data ? 1 : 0;
    if (fd>=0) {
        bool ok=write(fd,&policy,1)==1 && fsync(fd)==0;
        if (close(fd)!=0) ok=false;
        if (!ok) goto done;
    } else if (errno==EEXIST) {
        fd=open(marker,O_RDONLY);
        if (fd<0) goto done;
        unsigned char stored=255,extra;
        bool ok=read(fd,&stored,1)==1 && read(fd,&extra,1)==0;
        if (close(fd)!=0) ok=false;
        if (!ok || stored!=policy) { result=APP_STORE_INVALID;goto done; }
    } else { result=errno==ENOENT ? APP_STORE_NOT_FOUND : APP_STORE_IO;goto done; }
    const char *names[]={"active.bin","active.pending","versions","data"};
    for (unsigned i=0;i<(erase_data ? 4u : 3u);++i) {
        size=snprintf(path,APP_STORE_PATH_BYTES,"%s/%s/%s",root,id,names[i]);
        if (size<0 || size>=APP_STORE_PATH_BYTES) { result=APP_STORE_INVALID;goto done; }
        result=remove_tree(path,0);
        if (result!=APP_STORE_OK) goto done;
    }
    result=unlink(marker)==0 ? APP_STORE_OK : APP_STORE_IO;
done:
    free(path);free(marker);return result;
}
