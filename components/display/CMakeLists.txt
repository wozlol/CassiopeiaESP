idf_component_register(SRCS "display.c" "queued_io.c" INCLUDE_DIRS "include" PRIV_INCLUDE_DIRS "."
                       REQUIRES board a11_font
                       PRIV_REQUIRES esp_lcd hal soc esp_driver_spi esp_driver_ledc esp_driver_gpio freertos esp_timer esp_system)
