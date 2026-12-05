#include "app_store.h"
#include "app_store_fs.h"
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>

int app_store_catalog(const char *root,const char *current,bool advance,
                      app_store_record_t *out,unsigned *count)
{
    if (!root || !out || !count) return APP_STORE_INVALID;
    *count=0;memset(out,0,sizeof(*out));
    DIR *dir=opendir(root);
    if (!dir) return APP_STORE_IO;
    app_store_record_t *item=calloc(1,sizeof(*item)),*first=calloc(1,sizeof(*first));
    char *path=malloc(APP_STORE_PATH_BYTES);
    int result=item && first && path ? APP_STORE_NOT_FOUND : APP_STORE_IO;
    bool selected=false,corrupt=false;
    if (item && first && path) for (;;) {
        errno=0;
        struct dirent *entry=readdir(dir);
        if (!entry) { if(errno)result=APP_STORE_IO;break; }
        if (entry->d_name[0]=='.') continue;
        int length=snprintf(path,APP_STORE_PATH_BYTES,"%s/%s",root,entry->d_name);
        struct stat info;
        if (length<0 || length>=APP_STORE_PATH_BYTES) { result=APP_STORE_IO;break; }
        if (app_store_path_stat(path,&info)!=0) { result=APP_STORE_IO;break; }
        if (!S_ISDIR(info.st_mode)) continue;
        int found=app_store_read_active(root,entry->d_name,item);
        if (found!=APP_STORE_OK) {
            if (found!=APP_STORE_NOT_FOUND) corrupt=true;
            continue;
        }
        ++*count;
        if (!first->version || strcmp(item->app_id,first->app_id)<0) *first=*item;
        bool exact=current && !strcmp(item->app_id,current);
        if (!advance && exact) { *out=*item;selected=true; }
        else if (!selected && current && strcmp(item->app_id,current)>0
                && (!out->version || strcmp(item->app_id,out->app_id)<0)) *out=*item;
        result=APP_STORE_OK;
    }
    if (result!=APP_STORE_IO) {
        if (*count && !out->version) *out=*first;
        if (!*count && corrupt) result=APP_STORE_INVALID;
    }
    free(item);free(first);free(path);
    if (closedir(dir)!=0) result=APP_STORE_IO;
    return result;
}
