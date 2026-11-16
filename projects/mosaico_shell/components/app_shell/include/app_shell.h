#pragma once
#include "esp_gsp.h"
#include "mosaico_system_v1.h"
#include "mosaico_media_v1.h"
#include <stdint.h>

typedef struct app_shell *app_shell_handle_t;
typedef enum { SHELL_HOME, SHELL_OPENING, SHELL_WAITING, SHELL_STOPPING,
    SHELL_INSTALL, SHELL_DELETE, SHELL_DELETING, SHELL_MANAGE,
    SHELL_SETTINGS,SHELL_WIFI,SHELL_WIFI_PASSWORD,SHELL_BLUETOOTH,
    SHELL_WIFI_FORGET,SHELL_BT_DEVICE,SHELL_BT_FORGET } shell_page_t;
typedef enum { CONN_SETTINGS,CONN_WIFI,CONN_BLUETOOTH,CONN_BACK,CONN_WIFI_TOGGLE,
    CONN_WIFI_SCAN,CONN_WIFI_NEXT,CONN_WIFI_SELECT,CONN_WIFI_JOIN,CONN_WIFI_DISCONNECT,
    CONN_WIFI_FORGET_PROMPT,CONN_WIFI_FORGET_CONFIRM,CONN_BT_TOGGLE,CONN_BT_ADVERTISE,
    CONN_BT_SELECT,CONN_BT_DISCONNECT,CONN_BT_FORGET_PROMPT,CONN_BT_FORGET_CONFIRM } shell_connection_action_t;
typedef enum { SHELL_ERROR_NONE, SHELL_ERROR_START, SHELL_ERROR_STOP, SHELL_ERROR_RUNTIME,
    SHELL_ERROR_MANAGE } shell_error_t;
typedef enum { SHELL_ADD_APP, SHELL_EDIT_APPS, SHELL_DELETE_PROMPT,
    SHELL_TOGGLE_DATA, SHELL_DELETE_CONFIRM, SHELL_NEXT_APP } shell_manage_action_t;
enum { SHELL_APPS_PER_PAGE=6 };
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
    unsigned app_offset;
    mosaico_connection_snapshot_t connections;
    char selected_ssid[33],selected_peer[18];
    unsigned wifi_offset;
} app_shell_snapshot_t;
typedef struct {
    void *context;
    /* Nonblocking queue submissions, never perform file/network work here. */
    bool (*open_mirror)(void *context);
    bool (*select_app)(void *context,const char *app_id,bool manage);
    bool (*return_home)(void *context);
    bool (*manage)(void *context, shell_manage_action_t action);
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
esp_gsp_config_t app_shell_bundle_config(void);
void app_shell_video_bindings(uint16_t *canvas,uint16_t *visible);

esp_gsp_err_t app_shell_photo_share_view(esp_gsp_handle_t ui,const mosaico_photo_share_view *view);
esp_gsp_err_t app_shell_photo_share_hide(esp_gsp_handle_t ui);
/* Owner-task view setters; callbacks remain in the resident shell. */
esp_gsp_err_t app_shell_camera_view(esp_gsp_handle_t ui,const mosaico_camera_view *view);
esp_gsp_err_t app_shell_camera_hide(esp_gsp_handle_t ui);
