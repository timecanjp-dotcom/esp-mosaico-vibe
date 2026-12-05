#include "app_store_hash.h"
#include <CommonCrypto/CommonDigest.h>
#include <stdio.h>
#include <stdlib.h>

int app_store_hash_file(const char *path,size_t expected,uint8_t digest[32])
{
    FILE *file=fopen(path,"rb");
    if (!file) return -1;
    unsigned char buffer[128]; CC_SHA256_CTX hash;
    CC_SHA256_Init(&hash);
    size_t size=0,n;
    while ((n=fread(buffer,1,sizeof(buffer),file))!=0) {
        size+=n;CC_SHA256_Update(&hash,buffer,(CC_LONG)n);
    }
    int error=ferror(file);int closed=fclose(file);
    CC_SHA256_Final(digest,&hash);
    return !error && !closed && size==expected ? 0 : -1;
}
