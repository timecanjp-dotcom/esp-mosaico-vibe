#include "app_transfer.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
/* Framed stdin/stdout harness exercises production C across many commands.
 * Empty frame emulates a reboot by dropping RAM state without deleting files. */
int main(int argc,char **argv)
{
    if (argc!=2) return 2;
    app_transfer_t *ctx=app_transfer_create(argv[1]);
    uint8_t *bytes=malloc(APP_TRANSFER_MAX_REQUEST+1);
    if (!ctx || !bytes) return 3;
    uint8_t header[4],response[12];
    while (fread(header,1,4,stdin)==4) {
        uint32_t size=(uint32_t)header[0]|(uint32_t)header[1]<<8|
                      (uint32_t)header[2]<<16|(uint32_t)header[3]<<24;
        if (size>APP_TRANSFER_MAX_REQUEST+1 || fread(bytes,1,size,stdin)!=size) return 4;
        if (!size) {
            app_transfer_destroy(ctx);ctx=app_transfer_create(argv[1]);
            if (!ctx) return 5;
            continue;
        }
        app_transfer_execute(ctx,bytes,size,response);
        if (fwrite(response,1,sizeof(response),stdout)!=sizeof(response)) return 6;
    }
    app_transfer_destroy(ctx);free(bytes);
    return 0;
}
