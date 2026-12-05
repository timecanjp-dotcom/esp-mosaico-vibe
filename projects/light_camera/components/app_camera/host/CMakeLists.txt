cmake_minimum_required(VERSION 3.20)
project(camera_backend LANGUAGES C)
get_filename_component(WORKSPACE "${CMAKE_CURRENT_LIST_DIR}/../../../../.." ABSOLUTE)
if(NOT ESP_GSP_COMPONENT_DIR)
    set(ESP_GSP_COMPONENT_DIR "${WORKSPACE}/projects/mosaico_shell/managed_components/espressif__esp-gsp")
endif()
add_subdirectory("${ESP_GSP_COMPONENT_DIR}/tools/sim_bridge" sim_bridge)
gsp_add_backend(camera_backend
    SOURCES "${WORKSPACE}/projects/mosaico_shell/components/app_platform/platform_photo_review.c"
        "${WORKSPACE}/projects/mosaico_shell/components/app_photo_share/photo_share.c"
        "${WORKSPACE}/development/app-container/recorder/recorder_filename.c"
        ../app_camera.c ../app_camera_ui.c ../camera_filter.c platform_pc.c native_jpeg.c
        "${WORKSPACE}/projects/mosaico_shell/components/app_photo_share/photo_qr.c"
        "${WORKSPACE}/projects/mosaico_shell/components/app_photo_share/third_party/qrcodegen.c"
    INCLUDE_DIRECTORIES . "${WORKSPACE}/projects/mosaico_shell/components/app_platform/private" ../include
        "${WORKSPACE}/development/app-container/recorder"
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

target_compile_definitions(camera_backend PRIVATE MOSAICO_REVIEW_NATIVE=1)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_target(camera_ui_ids
    COMMAND "${Python3_EXECUTABLE}" "${WORKSPACE}/projects/light_camera/tools/prepare_ui.py"
        --api "${CMAKE_CURRENT_BINARY_DIR}/camera_backend_assets/bundle_gsp.api.json" --output "${CMAKE_CURRENT_BINARY_DIR}"
    DEPENDS camera_backend_bundle VERBATIM)
add_dependencies(camera_backend camera_ui_ids)
target_include_directories(camera_backend PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
