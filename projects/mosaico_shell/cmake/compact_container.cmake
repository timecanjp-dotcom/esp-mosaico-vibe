# Keep all protocol/features; size-optimize control/setup/storage code only.
# Pixel conversion, frame ingress (HTTP server/lwIP), display and DMA drivers,
# and the GSP prebuilt rendering core retain the normal performance flags.
# The native/pinned build remains authoritative for link/partition acceptance.
if(NOT "$ENV{MOSAICO_SIZE_PROFILE}" STREQUAL "baseline")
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
    message(STATUS "Mosaico compact profile: control/connection/storage -Os; frame/display paths unchanged")
endif()
