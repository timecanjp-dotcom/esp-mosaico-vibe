set(headphones_source)
if(CONFIG_BT_A2DP_ENABLE)
    set(headphones_source "app_headphones.c")
endif()
idf_component_register(SRCS ${headphones_source} INCLUDE_DIRS "include"
    PRIV_REQUIRES bt esp_iris freertos log nvs_flash)
