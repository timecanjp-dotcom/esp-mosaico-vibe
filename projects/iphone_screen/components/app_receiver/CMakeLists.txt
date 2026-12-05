idf_component_register(SRCS "app_receiver.c" "frame_display.c"
    INCLUDE_DIRS "include" PRIV_INCLUDE_DIRS "."
    PRIV_REQUIRES app_shutter esp_wifi esp_event esp_netif esp_http_server esp_timer
        esp_driver_jpeg esp_lcd esp-mosaico-bsp esp_lcd_touch freertos)
