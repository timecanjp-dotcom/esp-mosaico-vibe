set(shutter_source "app_shutter.c")
if(CONFIG_BT_A2DP_ENABLE AND NOT CONFIG_BT_NIMBLE_ENABLED)
    set(shutter_source "app_shutter_bluedroid.c")
endif()
idf_component_register(SRCS ${shutter_source} INCLUDE_DIRS "include"
    PRIV_REQUIRES bt esp_hid esp_event freertos nvs_flash)
