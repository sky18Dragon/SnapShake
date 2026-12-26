idf_component_register(SRCS "camera_link.cpp" "hotspot.cpp"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES camera ricoh esp_event esp_netif esp_timer esp_wifi)
