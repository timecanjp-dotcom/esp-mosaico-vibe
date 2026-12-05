#pragma once
#include <sys/stat.h>

/* This store is mounted exclusively on LittleFS on device. LittleFS cannot
 * create symbolic links, and pinned IDF declares but does not implement lstat.
 * Host filesystems do have links: inspect the link itself before any traversal. */
static inline int app_store_path_stat(const char *path,struct stat *info)
{
#ifdef ESP_PLATFORM
    return stat(path,info);
#else
    return lstat(path,info);
#endif
}
