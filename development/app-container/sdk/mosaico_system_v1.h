#pragma once
#include "mosaico_app_v2.h"
#include <stdbool.h>

enum { MOSAICO_SYSTEM_ABI=1, MOSAICO_WIFI_NETWORKS=8, MOSAICO_BT_PEERS=3 };
typedef enum { MOSAICO_WIFI_OFF, MOSAICO_WIFI_IDLE, MOSAICO_WIFI_CONNECTING,
    MOSAICO_WIFI_IP_READY, MOSAICO_WIFI_FAILED } mosaico_wifi_state_t;
typedef struct { char ssid[33];int8_t rssi;uint8_t secure; } mosaico_wifi_network_t;
typedef struct {
    uint32_t revision;
    mosaico_wifi_state_t state;
    bool enabled,scanning,ap_active,configured,suspended;
    uint8_t count;
    char ssid[33],ip[16];
    int error;
    mosaico_wifi_network_t networks[MOSAICO_WIFI_NETWORKS];
} mosaico_wifi_snapshot_t;
typedef struct {
    bool available,enabled,connected,encrypted,pending,advertising;
    uint8_t count;
    int error;
    char name[32],peer[18],bonded[MOSAICO_BT_PEERS][18];
} mosaico_bt_snapshot_t;
typedef struct { mosaico_wifi_snapshot_t wifi;mosaico_bt_snapshot_t bluetooth; } mosaico_connection_snapshot_t;
typedef struct { int transport_error,http_status;uint32_t total;bool done; } mosaico_http_result_t;
/* System context is resident. APIs are called only on the App owner task.
 * HTTP copies URL/body and only copies response bytes back during read: no
 * asynchronous callback enters ELF. Poll BUSY while pending; finish releases
 * a completed result. platform.close drains/cancels this App's outstanding job.
 * IP_READY means DHCP address, not certified Internet access. No credentials
 * are included in the snapshot. GET=0/POST=1, body<=4096, response<=16384 bytes. */
typedef struct mosaico_system_v1 {
    uint32_t abi,size;
    void *context;
    int (*connections)(void *,mosaico_connection_snapshot_t *);
    int (*http_start)(void *,const char *url,unsigned post,const char *content_type,
                      const uint8_t *body,size_t length,uint32_t *token);
    int (*http_read)(void *,uint32_t token,size_t offset,uint8_t *,size_t capacity,
                     size_t *copied,mosaico_http_result_t *);
    int (*http_finish)(void *,uint32_t token);
} mosaico_system_v1;
/* Optional ABI-2 host tail. Existing host/platform structs remain byte-for-byte
 * unchanged, including sizeof(), so old independent ELFs need no rebuild. */
typedef struct { mosaico_host_v2 base;const mosaico_system_v1 *system; } mosaico_host_system_v2;
static inline const mosaico_system_v1 *mosaico_system_services(const mosaico_host_v2 *host)
{
    if (!host || host->abi!=MOSAICO_LIFECYCLE_ABI || host->size<sizeof(mosaico_host_system_v2)) return NULL;
    const mosaico_system_v1 *s=((const mosaico_host_system_v2 *)host)->system;
    return s && s->abi==MOSAICO_SYSTEM_ABI && s->size>=sizeof(*s) ? s : NULL;
}
