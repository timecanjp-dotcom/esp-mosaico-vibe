#pragma once
#include <stdint.h>
#include <stddef.h>
#define MOSAICO_UI_ABI 1u
/* One foreground 480x480 RGB565 bundle. Numeric binds/actions are generated
 * together with the App's bundle, so resource and code revisions are atomic.
 * open copies immutable bytes before returning; no ELF callback is retained.
 * All services run on the foreground owner task. close is retryable while
 * render/presenter fences drain; the ELF cannot unload before it succeeds. */
typedef struct {
    uint32_t size;
    const void *bundle;
    size_t bundle_size;
    uint16_t canvas_bind,visible_bind,home_action,reserved;
} mosaico_ui_config_v1;
typedef struct mosaico_ui_v1 {
    uint32_t abi,size;
    void *context;
    int (*open)(void *,const mosaico_ui_config_v1 *);
    int (*text)(void *,uint16_t bind,const char *);
    int (*visible)(void *,uint16_t bind,uint32_t visible);
    /* OK: one event, BUSY: empty, ERROR: overflow/failure. Home is handled
     * by the resident shell; event IDs never invoke ELF from a render task. */
    int (*next_event)(void *,uint16_t *action);
    int (*close)(void *);
    /* Optional tail. Move a named component with bounded dynamic X/Y. */
    int (*position)(void *,uint32_t component,int32_t x,int32_t y);
} mosaico_ui_v1;
