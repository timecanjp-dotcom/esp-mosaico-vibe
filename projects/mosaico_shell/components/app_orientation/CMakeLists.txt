idf_component_register(SRCS "app_orientation.c" "orientation_filter.c"
    INCLUDE_DIRS "include"
    REQUIRES esp-gsp esp_common
    PRIV_REQUIRES esp-mosaico-bsp freertos log)
