idf_component_register(SRCS "main.c" "show.c" INCLUDE_DIRS "."
                       REQUIRES bsp codecraft_config esp_psram esp_timer nvs_flash snapshake_core
                       EMBED_FILES "photos/test_portrait.pgm" "photos/test_landscape.pgm")
