idf_component_register(
    SRCS "main.c"
    REQUIRES opendroneid esp_wifi esp_event esp_netif nvs_flash bt esp_timer esp_driver_uart esp_driver_usb_serial_jtag
)
