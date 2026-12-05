#pragma once
#include "esp_gsp.h"
#include "app_headphones_state.h"
#include "mosaico_system_v1.h"
#include "mosaico_media_v1.h"
#include <stdint.h>

typedef struct app_shell *app_shell_handle_t;
typedef enum { SHELL_HOME, SHELL_OPENING, SHELL_WAITING, SHELL_STOPPING,
    SHELL_INSTALL, SHELL_DELETE, SHELL_DELETING, SHELL_MANAGE,
    SHELL_SETTINGS,SHELL_WIFI,SHELL_WIFI_PASSWORD,SHELL_BLUETOOTH,
    SHELL_WIFI_FORGET,SHELL_BT_DEVICE,SHELL_BT_FORGET,SHELL_HOTSPOT,SHELL_HEADPHONES } shell_page_t;
typedef enum { CONN_SETTINGS,CONN_WIFI,CONN_BLUETOOTH,CONN_BACK,CONN_WIFI_TOGGLE,
    CONN_WIFI_SCAN,CONN_WIFI_NEXT,CONN_WIFI_SELECT,CONN_WIFI_JOIN,CONN_WIFI_DISCONNECT,
    CONN_WIFI_FORGET_PROMPT,CONN_WIFI_FORGET_CONFIRM,CONN_BT_TOGGLE,CONN_BT_ADVERTISE,
    CONN_BT_SELECT,CONN_BT_DISCONNECT,CONN_BT_FORGET_PROMPT,CONN_BT_FORGET_CONFIRM,
    CONN_BRIGHTNESS_SET,CONN_HEADPHONES,CONN_HEADPHONE_SCAN,CONN_HEADPHONE_CONNECT,
    CONN_HEADPHONE_DISCONNECT,CONN_HEADPHONE_NEXT,CONN_ACTION_COUNT } shell_connection_action_t;
typedef enum { SHELL_ERROR_NONE, SHELL_ERROR_START, SHELL_ERROR_STOP, SHELL_ERROR_RUNTIME,
    SHELL_ERROR_MANAGE, SHELL_ERROR_HOTSPOT } shell_error_t;
typedef enum { SHELL_ADD_APP, SHELL_EDIT_APPS, SHELL_DELETE_PROMPT,
    SHELL_TOGGLE_DATA, SHELL_DELETE_CONFIRM, SHELL_HOTSPOT_TOGGLE } shell_manage_action_t;
enum { SHELL_APPS_PER_PAGE=6, SHELL_HEADPHONES_PER_PAGE=3 };
typedef struct {
    uint32_t revision;
    shell_page_t page;
    shell_error_t error;
    unsigned app_count;
    bool mirror_installed;
    bool connected;
    bool erase_data;
    char app_name[49];
    char apps[SHELL_APPS_PER_PAGE][49];
    char adjacent_apps[2][SHELL_APPS_PER_PAGE][49]; /* Previous and next pages. */
    unsigned app_offset;
    mosaico_connection_snapshot_t connections;
    uint32_t pairing_code_plus_one;
    app_headphones_snapshot_t headphones;
    unsigned headphone_offset;
    char selected_ssid[33],selected_peer[18];
    unsigned wifi_offset;
    unsigned brightness_percent;
    int16_t clock_minute; /* Local minute of day, or -1 before time sync. */
    int8_t battery_percent; /* 0..100, or -1 when unavailable. */
    bool battery_charging;
    char hotspot_password[13];
} app_shell_snapshot_t;
typedef struct {
    void *context;
    /* Nonblocking queue submissions, never perform file/network work here. */
    bool (*open_mirror)(void *context);
    bool (*select_app)(void *context,const char *app_id,bool manage);
    bool (*return_home)(void *context);
    bool (*manage)(void *context, shell_manage_action_t action);
    /* Best-effort prefetch. The visible page is owned by the shell. */
    bool (*prefetch_catalog)(void *context, unsigned app_offset);
    void (*app_action)(void *,uint32_t action);
    void (*touch_changed)(void *context,bool pressed);
    bool (*connection_action)(void *,shell_connection_action_t,const char *argument);
    bool (*read)(void *context, app_shell_snapshot_t *snapshot);
    uint64_t (*time_ms)(void *context);
    /* Optional observation after all revision setters have completed/admitted.
     * This is not a display fence on device. Never block in this callback. */
    void (*applied)(void *context, uint32_t revision, esp_gsp_err_t error);
} app_shell_platform_t;
esp_gsp_err_t app_shell_create(esp_gsp_handle_t ui, const app_shell_platform_t *platform,
                              app_shell_handle_t *out);
/* Quiesce dispatch before destroy. UI must remain alive through cleanup. */
esp_gsp_err_t app_shell_destroy(app_shell_handle_t *handle);
/* Device-only embedded scene config; host backend uses its generated bundle. */
esp_err_t app_shell_bundle_config(esp_gsp_config_t *config);
void app_shell_video_bindings(uint16_t *canvas,uint16_t *visible);

/* Hide all foreground placeholders before handing off the shared LCD. */
esp_gsp_err_t app_shell_hide_foreground(esp_gsp_handle_t);
