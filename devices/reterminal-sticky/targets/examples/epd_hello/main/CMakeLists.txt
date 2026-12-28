idf_component_register(SRCS "main.c" "album.c" "photo_decode.c" "show.c" INCLUDE_DIRS "."
                       REQUIRES bsp camera_link codecraft_config esp_psram esp_timer nvs_flash snapshake_core
                                espressif__esp_new_jpeg)
