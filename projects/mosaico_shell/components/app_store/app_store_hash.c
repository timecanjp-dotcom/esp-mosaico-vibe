#include "app_store_hash.h"
#include "psa/crypto.h"
#include <stdio.h>
#include <stdlib.h>

int app_store_hash_file(const char *path,size_t expected,uint8_t digest[32])
{
    FILE *file=fopen(path,"rb");
    if (!file) return -1;
    uint8_t *buffer=malloc(4096);
    psa_hash_operation_t *operation=calloc(1,sizeof(*operation));
    if (!buffer || !operation) { free(buffer);free(operation);fclose(file);return -1; }
    *operation=psa_hash_operation_init();
    psa_status_t result=psa_crypto_init();
    if (result==PSA_SUCCESS) result=psa_hash_setup(operation,PSA_ALG_SHA_256);
    size_t total=0,n=0;
    while (result==PSA_SUCCESS && (n=fread(buffer,1,4096,file))!=0) {
        if (total>expected || n>expected-total) { result=PSA_ERROR_INVALID_ARGUMENT;break; }
        total+=n;result=psa_hash_update(operation,buffer,n);
    }
    if (ferror(file) || total!=expected) result=PSA_ERROR_INVALID_ARGUMENT;
    size_t digest_bytes=0;
    if (result==PSA_SUCCESS) result=psa_hash_finish(operation,digest,32,&digest_bytes);
    psa_hash_abort(operation);free(operation);free(buffer);
    int closed=fclose(file);
    return result==PSA_SUCCESS && digest_bytes==32 && closed==0 ? 0 : -1;
}
