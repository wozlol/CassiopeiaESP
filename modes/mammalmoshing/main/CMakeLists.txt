idf_component_register(SRCS "mm_esp.c" "mm_game.c" "mm_view.c" "mm_world.c" "mm_sky.c" "mm_data.c" "mm_save.c" INCLUDE_DIRS "."
                       PRIV_REQUIRES heap launcher_guard display a11_keys status_led prefs app_common sdcard esp_timer esp_system esp_hw_support freertos log)
