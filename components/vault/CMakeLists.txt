idf_component_register(SRCS "vault_core.c" "vault_vfs.c" INCLUDE_DIRS "include" REQUIRES monocypher PRIV_REQUIRES vfs esp_timer log esp_hw_support freertos)
