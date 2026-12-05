set(recorder_source "${CMAKE_CURRENT_LIST_DIR}/../../../../development/app-container/recorder")
idf_component_register(SRCS "app_platform.c" "platform_network.c" "platform_phone.c" "platform_ui.c" "platform_image.c" "platform_camera.c" "platform_motion_camera.c" "platform_photo_share.c" "platform_photo_thumbnail.c" "platform_photo_review.c" "camera_sound.c" "platform_audio.c" "platform_audio_hls.c" "platform_recorder.c" "platform_radio.c" "radio_catalog.c"
    "${recorder_source}/recorder_wav.c" "${recorder_source}/recorder_capture.c" "${recorder_source}/recorder_playback.c" "${recorder_source}/recorder_subtitles.c"
    INCLUDE_DIRS "include" PRIV_INCLUDE_DIRS "private" "${recorder_source}"
    REQUIRES esp-gsp app_runtime
    PRIV_REQUIRES app_display esp_driver_gpio mosaico_module_mgr app_headphones nvs_flash app_orientation app_navigation app_connectivity app_photo_share app_storage esp_hw_support esp_wifi esp_event esp_netif esp_http_server esp_timer
        esp_driver_jpeg esp_driver_ppa esp_mm esp_codec_dev esp-mosaico-bsp esp_lcd_touch freertos app_shutter log joltwallet__littlefs mosaico_module_camera mosaico_module_interact_keys espressif__esp_audio_simple_player esp_http_client mbedtls)

# Control wrappers only; frame ingress, JPEG pixels and display keep normal flags.
if(NOT "$ENV{MOSAICO_SIZE_PROFILE}" STREQUAL "baseline")
    set_source_files_properties(app_platform.c platform_photo_share.c platform_photo_review.c platform_camera.c platform_motion_camera.c platform_ui.c platform_recorder.c
        PROPERTIES COMPILE_OPTIONS "-Os")
endif()

if(CONFIG_BT_A2DP_ENABLE AND CONFIG_COMPILER_OPTIMIZATION_SIZE)
    set_property(SOURCE platform_image.c platform_photo_thumbnail.c APPEND PROPERTY COMPILE_OPTIONS -O2)
endif()
