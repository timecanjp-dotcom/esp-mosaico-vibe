set(recorder_source "${CMAKE_CURRENT_LIST_DIR}/../../../../development/app-container/recorder")
idf_component_register(SRCS "photo_share.c" "photo_qr.c" "third_party/qrcodegen.c"
    "${recorder_source}/recorder_filename.c"
    INCLUDE_DIRS "include" PRIV_INCLUDE_DIRS "third_party" "${recorder_source}")
