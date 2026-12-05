cmake_minimum_required(VERSION 3.20)
project(motion_camera_preview LANGUAGES C)
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)

get_filename_component(workspace "${CMAKE_CURRENT_LIST_DIR}/../../../../.." ABSOLUTE)
if(NOT ESP_GSP_COMPONENT_DIR)
    set(ESP_GSP_COMPONENT_DIR "${workspace}/projects/mosaico_shell/managed_components/espressif__esp-gsp")
endif()
add_subdirectory("${ESP_GSP_COMPONENT_DIR}/tools/sim_bridge" sim_bridge)
set(ids "${CMAKE_CURRENT_BINARY_DIR}/ui_ids")
add_custom_target(motion_camera_ids
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/../../../tools/build_app.py" --ui-ids "${ids}"
    BYPRODUCTS "${ids}/motion_camera_ui_ids.h"
    VERBATIM)
gsp_add_backend(motion_camera_preview
    SOURCES ../app_motion_camera.c platform_pc.c
    INCLUDE_DIRECTORIES ../include "${workspace}/development/app-container/sdk" "${ids}"
    SCENES ../ui/main.json)
add_dependencies(motion_camera_preview motion_camera_ids)
