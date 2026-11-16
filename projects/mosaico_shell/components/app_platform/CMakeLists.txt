idf_component_register(SRCS "app_platform.c" "platform_network.c" "platform_image.c" "platform_camera.c" "platform_photo_share.c"
    INCLUDE_DIRS "include" PRIV_INCLUDE_DIRS "private"
    REQUIRES esp-gsp app_runtime
    PRIV_REQUIRES app_connectivity app_photo_share app_storage esp_hw_support esp_wifi esp_event esp_netif esp_http_server esp_timer
        esp_driver_jpeg esp-mosaico-bsp esp_lcd_touch freertos app_shutter log app_shell joltwallet__littlefs mosaico_module_camera)
