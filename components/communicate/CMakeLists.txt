idf_component_register(
    SRCS "wifi_sta.c" "web_server.c"
    INCLUDE_DIRS "include"
    REQUIRES sensor_types analysis esp_wifi esp_netif esp_event nvs_flash esp_http_server
)
