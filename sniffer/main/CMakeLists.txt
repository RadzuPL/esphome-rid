idf_component_register(
    SRCS "main.c" "proto.c" "rid_parse.c" "tracker.c" "wifi_rx.c" "ble_rx.c"
    INCLUDE_DIRS "."
    REQUIRES opendroneid esp_wifi esp_event nvs_flash bt driver esp_timer esp_app_format
)
