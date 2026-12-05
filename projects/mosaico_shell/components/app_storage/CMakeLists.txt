idf_component_register(SRCS "app_storage.c" INCLUDE_DIRS "include"
    REQUIRES esp_common PRIV_REQUIRES joltwallet__littlefs esp_partition log app_store espressif__zlib)

idf_component_get_property(littlefs_dir joltwallet__littlefs COMPONENT_DIR)
target_include_directories(${COMPONENT_LIB} PRIVATE "${littlefs_dir}/src/littlefs")
target_compile_definitions(${COMPONENT_LIB} PRIVATE LFS_CONFIG=lfs_config.h)

if(MOSAICO_BUNDLED_APPS)
    idf_build_get_property(python PYTHON)
    set(generator "${CMAKE_CURRENT_SOURCE_DIR}/build_bundled_apps.py")
    set(metadata "${CMAKE_CURRENT_SOURCE_DIR}/../../../../development/app-container/tools/prepare_device_package.py")
    set(bundle "${CMAKE_CURRENT_BINARY_DIR}/bundled_apps.bin")
    set(assembly "${CMAKE_CURRENT_BINARY_DIR}/bundled_apps.S")
    add_custom_command(OUTPUT "${bundle}"
        COMMAND "${python}" "${generator}" "${MOSAICO_BUNDLED_APPS}" "${bundle}"
        DEPENDS "${generator}" "${metadata}" "${MOSAICO_BUNDLED_APPS}" VERBATIM)
    file(WRITE "${assembly}" ".section .rodata\n.balign 4\n.global bundled_apps_start\n.global bundled_apps_end\nbundled_apps_start:\n.incbin \"${bundle}\"\nbundled_apps_end:\n")
    set_source_files_properties("${assembly}" PROPERTIES OBJECT_DEPENDS "${bundle}")
    target_sources(${COMPONENT_LIB} PRIVATE app_storage_seed.c "${assembly}")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE MOSAICO_HAS_BUNDLED_APPS)
endif()
