idf_component_register(SRCS "app_connectivity.c" "connection_http.c"
    INCLUDE_DIRS "include" PRIV_INCLUDE_DIRS "private"
    REQUIRES app_runtime esp_common
    PRIV_REQUIRES esp_wifi esp_event esp_netif nvs_flash esp_http_client mbedtls
        esp_timer app_shutter freertos log)
