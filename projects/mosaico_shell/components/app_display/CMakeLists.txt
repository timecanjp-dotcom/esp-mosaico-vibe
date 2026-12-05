idf_component_register(SRCS "app_display.c" "display_dma_budget.c" "display_brightness.c"
    INCLUDE_DIRS "include"
    REQUIRES esp-gsp
    PRIV_REQUIRES esp-mosaico-bsp esp_lcd esp_display_present log nvs_flash)
target_link_options(${COMPONENT_LIB} INTERFACE
    "-Wl,--wrap=spi_bus_initialize"
    "-Wl,--wrap=esp_lcd_new_panel_io_spi"
    # Wrappers live in this static archive, before the BSP's call sites.
    # Force extraction instead of relying on archive scan order for --wrap.
    "-Wl,--undefined=__wrap_spi_bus_initialize"
    "-Wl,--undefined=__wrap_esp_lcd_new_panel_io_spi")
