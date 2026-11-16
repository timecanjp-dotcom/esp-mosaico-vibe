#pragma once
#include <stdint.h>
#define MOSAICO_APP_ABI 1u
/* Shared-address-space ABI, not a process sandbox. Entry receives this host
 * table as argv[0]. App must not retain it or spawn tasks after returning. */
typedef struct {
    uint32_t abi;
    uint32_t size;
    void (*report)(const char *app_id, uint32_t version);
} mosaico_host_v1;
