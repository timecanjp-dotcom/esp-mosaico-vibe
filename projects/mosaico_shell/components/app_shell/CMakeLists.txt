idf_component_register(SRCS "app_shell.c" "app_shell_bundle.c" INCLUDE_DIRS "include"
    REQUIRES esp-gsp app_runtime app_headphones PRIV_REQUIRES app_navigation app_photo_share espressif__zlib)
# Explicit repair builds can retain the byte-identical, previously deployed UI.
# Normal builds still compile the authored scene through gsp_add_bundle.
if(CONFIG_BT_A2DP_ENABLE AND DEFINED ENV{MOSAICO_APPROVED_SHELL_BUNDLE})
    message(FATAL_ERROR "The headphones profile builds its compressed desktop bundle from source")
elseif(DEFINED ENV{MOSAICO_APPROVED_SHELL_BUNDLE})
    set(approved_bundle "$ENV{MOSAICO_APPROVED_SHELL_BUNDLE}")
    if(NOT EXISTS "${approved_bundle}/bundle.gspb" OR NOT EXISTS "${approved_bundle}/bundle_gsp.h")
        message(FATAL_ERROR "Approved shell bundle missing")
    endif()
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/approved_bundle.S"
        ".section .rodata\n.balign 64\n.global bundle_start\nbundle_start:\n.incbin \"${approved_bundle}/bundle.gspb\"\n.global bundle_end\nbundle_end:\n")
    target_sources(${COMPONENT_LIB} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/approved_bundle.S")
    target_include_directories(${COMPONENT_LIB} PRIVATE "${approved_bundle}")
else()
    idf_build_get_property(idf_python PYTHON)
    include(ui/catalog_scene.cmake)
    generate_catalog_scene("${idf_python}" "${CMAKE_CURRENT_SOURCE_DIR}/ui" catalog_scene)
    gsp_add_bundle(${COMPONENT_LIB} SCENES "${catalog_scene}" PIXEL_FORMAT rgb565 SYMBOL bundle)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE MOSAICO_COMPRESSED_SHELL_BUNDLE)
    set(bundle_dir "${CMAKE_CURRENT_BINARY_DIR}/gsp_gen_bundle")
    set(compressed_bundle "${bundle_dir}/bundle.z")
    set(bundle_assembly "${CMAKE_CURRENT_BINARY_DIR}/bundle_compressed.S")
    set_source_files_properties("${bundle_dir}/bundle_embed.S" PROPERTIES HEADER_FILE_ONLY TRUE)
    idf_build_get_property(idf_python PYTHON)
    add_custom_command(
        OUTPUT "${compressed_bundle}"
        COMMAND "${idf_python}" "${CMAKE_CURRENT_LIST_DIR}/compress_bundle.py"
                "${bundle_dir}/bundle.gspb" "${compressed_bundle}"
        DEPENDS "${bundle_dir}/bundle.gspb" "${CMAKE_CURRENT_LIST_DIR}/compress_bundle.py"
        VERBATIM)
    configure_file(bundle_compressed.S.in "${bundle_assembly}" @ONLY)
    set_source_files_properties("${bundle_assembly}" PROPERTIES OBJECT_DEPENDS "${compressed_bundle}")
    target_sources(${COMPONENT_LIB} PRIVATE "${bundle_assembly}")
endif()
