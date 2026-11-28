idf_component_register(SRCS "app_switch.c" "app_camera.c" INCLUDE_DIRS "include" PRIV_REQUIRES app_update esp_partition esp_system status_led a11_keys prefs esp_hw_support)
