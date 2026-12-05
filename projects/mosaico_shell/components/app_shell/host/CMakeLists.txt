cmake_minimum_required(VERSION 3.20)
project(shell_backend LANGUAGES C)
if(NOT ESP_GSP_COMPONENT_DIR)
    set(ESP_GSP_COMPONENT_DIR "${CMAKE_CURRENT_LIST_DIR}/../../../managed_components/espressif__esp-gsp")
endif()
add_subdirectory("${ESP_GSP_COMPONENT_DIR}/tools/sim_bridge" sim_bridge)
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
include(../ui/catalog_scene.cmake)
generate_catalog_scene("${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../ui" catalog_scene)
gsp_add_backend(shell_backend
    SOURCES ../app_shell.c ../../app_navigation/app_navigation.c platform_pc.c
        ../../app_photo_share/photo_qr.c ../../app_photo_share/third_party/qrcodegen.c
    INCLUDE_DIRECTORIES ../../app_photo_share/include ../../app_photo_share/third_party ../../app_platform/private ../include ../../app_navigation/include ../../app_headphones/include ../../../../../development/app-container/sdk
        ../../../../../projects/light_camera/components/app_camera/include
    SCENES "${catalog_scene}")
