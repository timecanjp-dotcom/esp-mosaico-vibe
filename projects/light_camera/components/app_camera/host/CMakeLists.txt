cmake_minimum_required(VERSION 3.20)
project(camera_backend LANGUAGES C)
get_filename_component(WORKSPACE "${CMAKE_CURRENT_LIST_DIR}/../../../../.." ABSOLUTE)
if(NOT ESP_GSP_COMPONENT_DIR)
    set(ESP_GSP_COMPONENT_DIR "${WORKSPACE}/projects/mosaico_shell/managed_components/espressif__esp-gsp")
endif()
add_subdirectory("${ESP_GSP_COMPONENT_DIR}/tools/sim_bridge" sim_bridge)
gsp_add_backend(camera_backend
    SOURCES ../app_camera.c ../camera_filter.c platform_pc.c native_jpeg.c
        "${WORKSPACE}/projects/mosaico_shell/components/app_photo_share/photo_qr.c"
        "${WORKSPACE}/projects/mosaico_shell/components/app_photo_share/third_party/qrcodegen.c"
        "${WORKSPACE}/projects/mosaico_shell/components/app_shell/app_shell.c"
        "${WORKSPACE}/projects/mosaico_shell/components/app_navigation/app_navigation.c"
    INCLUDE_DIRECTORIES ../include
        "${WORKSPACE}/projects/mosaico_shell/components/app_photo_share/include"
        "${WORKSPACE}/projects/mosaico_shell/components/app_photo_share/third_party" "${WORKSPACE}/development/app-container/sdk"
        "${WORKSPACE}/projects/mosaico_shell/components/app_shell/include"
        "${WORKSPACE}/projects/mosaico_shell/components/app_navigation/include"
    SCENES ../ui/main.json)
if(APPLE)
    target_link_libraries(camera_backend PRIVATE "-framework CoreGraphics" "-framework ImageIO" "-framework CoreFoundation")
else()
    message(FATAL_ERROR "This simulator JPEG adapter requires macOS ImageIO; device uses ESP-IDF JPEG.")
endif()
