# Keep upstream source unchanged; pin this small HTTP stack/buffer patch.
idf_component_get_property(audio_player_dir espressif__esp_audio_simple_player COMPONENT_DIR)
idf_component_get_property(audio_player_lib espressif__esp_audio_simple_player COMPONENT_LIB)
set(audio_pool_original "${audio_player_dir}/src/audio_simple_player_pool.c")
file(SHA256 "${audio_pool_original}" audio_pool_sha)
if(NOT audio_pool_sha STREQUAL "0773d1ea0ad9fa5bd28c3f5216334b8c4cb0de92e74f4a03f383115d22434ded")
    message(FATAL_ERROR "Audio player changed; review HTTP stack/buffer patch")
endif()
file(READ "${audio_pool_original}" audio_pool_source)
string(REPLACE "http_cfg.dir = ESP_GMF_IO_DIR_READER;"
    "http_cfg.dir = ESP_GMF_IO_DIR_READER;\n    http_cfg.io_cfg.thread.stack = 12288;\n    http_cfg.io_cfg.buffer_cfg.buffer_size = 262144;"
    audio_pool_source "${audio_pool_source}")
set(audio_pool_patched "${CMAKE_BINARY_DIR}/audio_player_pool.c")
file(WRITE "${audio_pool_patched}" "${audio_pool_source}")
set_source_files_properties("${audio_pool_original}" TARGET_DIRECTORY ${audio_player_lib} PROPERTIES HEADER_FILE_ONLY TRUE)
target_sources(${audio_player_lib} PRIVATE "${audio_pool_patched}")
target_include_directories(${audio_player_lib} PRIVATE "${audio_player_dir}/src")
