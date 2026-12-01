// SPDX-License-Identifier: Apache-2.0
// esphome-rid sniffer: receives Direct Remote ID and reports it over UART0.
#include "proto.h"
#include "tracker.h"
#include "wifi_rx.h"
#include "ble_rx.h"

#include "esp_app_desc.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *reset_reason(void)
{
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "poweron";
    case ESP_RST_EXT:     return "ext";
    case ESP_RST_SW:      return "sw";
    case ESP_RST_PANIC:   return "panic";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:     return "wdt";
    case ESP_RST_BROWNOUT:return "brownout";
    default:              return "other";
    }
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();  // needed by the Wi-Fi/BT stacks
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    proto_init();
    tracker_init();
    proto_send("hello", "\"proto\":%d,\"fw\":\"%s\",\"chip\":\"%s\",\"reset\":\"%s\"",
               PROTO_VERSION, esp_app_get_description()->version, CONFIG_IDF_TARGET,
               reset_reason());

    wifi_rx_start();
    ble_rx_start();

    // TODO(cmd): RX task reading UART0 lines -> proto_parse_line() -> ping/reboot/cfg.

    int64_t next_stat = esp_timer_get_time();
    for (;;) {
        tracker_tick();
        int64_t now = esp_timer_get_time();
        if (now >= next_stat) {
            proto_send("stat",
                       "\"up\":%lld,\"drones\":%d,\"rx\":{\"wifi_beacon\":%lu,\"wifi_nan\":%lu,"
                       "\"ble_legacy\":%lu,\"ble_lr\":%lu},\"heap\":%lu",
                       now / 1000000, tracker_count(),
                       (unsigned long)tracker_rx_count(RID_SRC_WIFI_BEACON),
                       (unsigned long)tracker_rx_count(RID_SRC_WIFI_NAN),
                       (unsigned long)tracker_rx_count(RID_SRC_BLE_LEGACY),
                       (unsigned long)tracker_rx_count(RID_SRC_BLE_LR),
                       (unsigned long)esp_get_free_heap_size());
            next_stat = now + 10 * 1000000;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
