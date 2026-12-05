cmake_minimum_required(VERSION 3.20)
project(hourglass_preview LANGUAGES C)
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)

get_filename_component(workspace "${CMAKE_CURRENT_LIST_DIR}/../../../../.." ABSOLUTE)
if(NOT ESP_GSP_COMPONENT_DIR)
    set(ESP_GSP_COMPONENT_DIR "${workspace}/projects/mosaico_shell/managed_components/espressif__esp-gsp")
endif()
add_subdirectory("${ESP_GSP_COMPONENT_DIR}/tools/sim_bridge" sim_bridge)
set(ids "${CMAKE_CURRENT_BINARY_DIR}/ui_ids")
set(builder "${CMAKE_CURRENT_LIST_DIR}/../../../tools/build_app.py")
set(expanded "${CMAKE_CURRENT_BINARY_DIR}/hourglass_scene.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${builder}" ../ui/main.json)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${builder}" --scene "${expanded}"
    COMMAND_ERROR_IS_FATAL ANY)
add_custom_target(hourglass_ids
    COMMAND "${Python3_EXECUTABLE}" "${builder}" --ui-ids "${ids}"
    BYPRODUCTS "${ids}/hourglass_ui_ids.h"
    VERBATIM)
gsp_add_backend(hourglass_preview
    SOURCES ../app_hourglass.c platform_pc.c
    INCLUDE_DIRECTORIES ../include "${workspace}/development/app-container/sdk" "${ids}"
    SCENES ${expanded})
add_dependencies(hourglass_preview hourglass_ids)
