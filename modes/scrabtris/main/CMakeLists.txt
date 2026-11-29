idf_component_register(SRCS "scrabtris.c" INCLUDE_DIRS "." PRIV_REQUIRES heap launcher_guard display a11_keys status_led a11_font prefs app_common esp_timer esp_system freertos log
                       EMBED_FILES "../data/words.bin")
