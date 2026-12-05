#pragma once
#include <stdint.h>
#include "mosaico_hotspot.h"

#define MOSAICO_RADIO_ABI 1u
#define MOSAICO_RADIO_WIRE_HEADER "mosaico-radio-v1\n"
#define MOSAICO_RADIO_SSID MOSAICO_HOTSPOT_SSID
enum { MOSAICO_RADIO_STATIONS=16, MOSAICO_RADIO_NAME_BYTES=61, MOSAICO_RADIO_URL_BYTES=256,
       MOSAICO_RADIO_PASSWORD_BYTES=13,
       MOSAICO_RADIO_WIRE_BYTES=sizeof(MOSAICO_RADIO_WIRE_HEADER)-1
           +MOSAICO_RADIO_STATIONS*(MOSAICO_RADIO_NAME_BYTES+MOSAICO_RADIO_URL_BYTES) };
typedef struct {
    char name[MOSAICO_RADIO_NAME_BYTES],url[MOSAICO_RADIO_URL_BYTES];
} mosaico_radio_station;
typedef struct {
    uint32_t count;
    mosaico_radio_station stations[MOSAICO_RADIO_STATIONS];
} mosaico_radio_catalog;

/* Foreground online_radio only. open starts management on the shared AP and writes its
 * password. On partial open failure call close, which may require retries.
 * load runs outside the management session and copies the persisted catalog. */
typedef struct mosaico_radio_v1 {
    uint32_t abi,size;
    void *context;
    int (*load)(void *,mosaico_radio_catalog *);
    int (*open)(void *,char password[MOSAICO_RADIO_PASSWORD_BYTES]);
    int (*close)(void *);
} mosaico_radio_v1;
