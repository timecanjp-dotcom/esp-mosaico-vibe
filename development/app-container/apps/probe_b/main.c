#include "mosaico_app.h"
#ifndef APP_VERSION
#define APP_VERSION 1
#endif
int app_main(int argc, char **argv)
{
    if (argc != 1 || !argv || !argv[0]) return -1;
    const mosaico_host_v1 *host = (const void *)argv[0];
    if (host->abi != MOSAICO_APP_ABI || host->size < sizeof(*host) || !host->report) return -2;
    host->report("probe_b", APP_VERSION);
    return 0;
}
