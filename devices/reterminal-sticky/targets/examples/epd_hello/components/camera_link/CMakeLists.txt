idf_component_register(SRCS "camera_link.cpp" "original.cpp" "hotspot.cpp" "photo_info.cpp" "../geo/PlaceTable.cpp"
                       INCLUDE_DIRS "include"
                       REQUIRES snapshake_core
                       PRIV_REQUIRES geo bblanchon__arduinojson camera ricoh esp_event esp_http_client esp_netif esp_timer esp_wifi)
