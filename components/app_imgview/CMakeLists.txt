idf_component_register(SRCS "app_imgview.c" "jpeg_dc.c" "jpeg_fast.c" "jpeg_enc.c" "gif.c" INCLUDE_DIRS "include" PRIV_REQUIRES vault fatfs prefs stb_image heap display board touch esp_timer log esp_rom)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2)   # the viewer and its decoders are for speed, the rest of the program is for size
