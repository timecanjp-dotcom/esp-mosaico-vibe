#include "app_store.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
int main(int argc,char **argv)
{
    assert(argc==5);
    app_store_record_t *record=calloc(1,sizeof(*record));assert(record);
    int result=app_store_read_active(argv[1],argv[2],record);
    assert(result==atoi(argv[3]));
    if (result==APP_STORE_OK) {
        assert(!strcmp(record->app_id,argv[2]));
        assert(record->version==(unsigned)strtoul(argv[4],NULL,10));
        assert(strstr(record->executable,"/app.elf"));
    }
    free(record);return 0;
}
