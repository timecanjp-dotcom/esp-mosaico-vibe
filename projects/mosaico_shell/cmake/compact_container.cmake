# Keep all protocol/features; size-optimize control/setup/storage code only.
# App pixel/filter code, HTTP/lwIP, LCD transfer and the GSP core retain normal flags.
# Board, event and media-driver control wrappers use -Os; conversions and transfers stay in hardware.
# The native/pinned build remains authoritative for link/partition acceptance.
if(NOT "$ENV{MOSAICO_SIZE_PROFILE}" STREQUAL "baseline")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_LIST_DIR}/compact_components.txt")
    file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/compact_components.txt" compact_components)
    idf_build_get_property(compiled_components BUILD_COMPONENTS)
    foreach(component IN LISTS compact_components)
        if(component IN_LIST compiled_components)
            idf_component_get_property(component_lib ${component} COMPONENT_LIB)
            get_target_property(component_kind ${component_lib} TYPE)
            if(NOT component_kind STREQUAL "INTERFACE_LIBRARY")
                target_compile_options(${component_lib} PRIVATE -Os)
            endif()
        endif()
    endforeach()
    message(STATUS "Mosaico compact profile: control/connection/storage/media wrappers -Os; pixel/GSP/LCD paths unchanged")
endif()

if(CONFIG_BT_A2DP_ENABLE AND CONFIG_COMPILER_OPTIMIZATION_SIZE)
    # Preserve the normal optimization level for interactive frames and TCP/UDP.
    foreach(component app_display app_orientation esp_lcd lwip espressif__esp_display_present)
        idf_component_get_property(component_lib ${component} COMPONENT_LIB)
        target_compile_options(${component_lib} PRIVATE -O2)
    endforeach()
endif()
