cmake_minimum_required(VERSION 3.20)
project(spirit_level_preview LANGUAGES C)
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)

get_filename_component(workspace "${CMAKE_CURRENT_LIST_DIR}/../../../../.." ABSOLUTE)
if(NOT ESP_GSP_COMPONENT_DIR)
    set(ESP_GSP_COMPONENT_DIR "${workspace}/projects/mosaico_shell/managed_components/espressif__esp-gsp")
endif()
add_subdirectory("${ESP_GSP_COMPONENT_DIR}/tools/sim_bridge" sim_bridge)
set(ids "${CMAKE_CURRENT_BINARY_DIR}/ui_ids")
set(builder "${CMAKE_CURRENT_LIST_DIR}/../../../tools/build_app.py")
set(expanded "${CMAKE_CURRENT_BINARY_DIR}/level_scene.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${builder}" ../ui/main.json)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${builder}" --scene "${expanded}"
    COMMAND_ERROR_IS_FATAL ANY)
add_custom_target(spirit_level_ids
    COMMAND "${Python3_EXECUTABLE}" "${builder}" --ui-ids "${ids}"
    BYPRODUCTS "${ids}/spirit_level_ui_ids.h"
    VERBATIM)
gsp_add_backend(spirit_level_preview
    SOURCES ../app_spirit_level.c platform_pc.c
    INCLUDE_DIRECTORIES ../include "${workspace}/development/app-container/sdk" "${ids}"
    SCENES ${expanded})
add_dependencies(spirit_level_preview spirit_level_ids)
