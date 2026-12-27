# Hardware-independent SnapShake logic. Also compiled on the host by
# tests/snapshake_core/run.sh, so it must not include ESP-IDF headers.
idf_component_register(SRCS "src/snap_caption.c" "src/snap_caption_data.c" "src/snap_develop.c" "src/snap_frame.c"
                            "src/snap_intro.c" "src/snap_label.c" "src/snap_motion.c" "src/snap_pgm.c"
                       INCLUDE_DIRS "include")
target_compile_options(${COMPONENT_LIB} PRIVATE -O2)
