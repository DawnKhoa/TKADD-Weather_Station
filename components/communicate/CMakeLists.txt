idf_component_register(
    SRCS "communicate.c" "ble_adv.c" "mqtt_client.c"
    INCLUDE_DIRS "include"
    REQUIRES sensor_types esp_wifi esp_event esp_netif esp_http_server nvs_flash bt mqtt
)
