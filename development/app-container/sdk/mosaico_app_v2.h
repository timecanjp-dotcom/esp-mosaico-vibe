#pragma once
#include <stddef.h>
#include <stdint.h>

#define MOSAICO_LIFECYCLE_ABI 2u
enum { MOSAICO_OK = 0, MOSAICO_BUSY = 1, MOSAICO_ERROR = -1 };

/* All callbacks run on the container's owner task. stop is retryable: return
 * BUSY while draining work; OK guarantees no task, callback or DMA can still
 * reference the app's code/context. A failed start must also support stop. */
typedef struct mosaico_app_v2 {
    uint32_t abi;
    uint32_t size;
    const char *app_id;
    uint32_t version;
    int (*start)(void **context);
    int (*poll)(void *context);
    int (*stop)(void *context);
} mosaico_app_v2;

/* ELF entry publishes its descriptor once, then returns. The host table and
 * descriptor remain alive until stop completes and the image is unloaded.
 * This is a trusted, shared-address-space ABI, not a process sandbox. */
typedef struct mosaico_host_v2 {
    uint32_t abi;
    uint32_t size;
    void *context;
    int (*publish)(void *context, const mosaico_app_v2 *app);
    /* Optional tail extension. Older descriptors remain ABI 2 compatible.
     * Apps must check host.size before reading this field. */
    const struct mosaico_platform_v1 *platform;
} mosaico_host_v2;
