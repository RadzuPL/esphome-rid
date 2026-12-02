// SPDX-License-Identifier: Apache-2.0
// esphome-rid sniffer: receives Direct Remote ID and reports it over UART0.
#include "proto.h"
#include "tracker.h"
#include "wifi_rx.h"
#include "ble_rx.h"

#include <string.h>

#include "esp_app_desc.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "nvs_flash.h"
#include "soc/soc.h"
#if CONFIG_IDF_TARGET_ESP32S3
#include "soc/rtc_cntl_reg.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#if CONFIG_RID_XIAO_C6_EXT_ANTENNA
#define RID_BOARD "xiao"
#else
#define RID_BOARD "generic"
#endif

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

// Identity frame: sent at boot and again on `info`, so a bridge that
// restarted later still learns the firmware version, chip and board.
static void send_hello(void)
{
    proto_send("hello",
               "\"proto\":%d,\"fw\":\"%s\",\"chip\":\"%s\",\"board\":\"%s\",\"reset\":\"%s\"",
               PROTO_VERSION, esp_app_get_description()->version, CONFIG_IDF_TARGET, RID_BOARD,
               reset_reason());
}

// `download`: reboot into the ROM serial loader so the bridge can flash us
// without EN/BOOT wires. The ROM keeps entering download mode on every reset
// while FORCE_DOWNLOAD_BOOT is set; the bridge clears it when it is done.
static void enter_download_mode(void)
{
#if CONFIG_IDF_TARGET_ESP32S3
    vTaskDelay(pdMS_TO_TICKS(20));
    REG_SET_BIT(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
    esp_restart();
#else
    // ESP32-C6: not implemented; the bridge needs the EN/BOOT wires.
#endif
}

// Commands from the bridge. Matching on the type string is enough for the
// handful of commands we have; `cfg` will get a real parser when it exists.
static void cmd_task(void *arg)
{
    for (;;) {
        const char *json = proto_recv();
        if (strstr(json, "\"t\":\"ping\"")) {
            proto_send("pong", "%s", "");
        } else if (strstr(json, "\"t\":\"info\"")) {
            send_hello();
        } else if (strstr(json, "\"t\":\"download\"")) {
            enter_download_mode();
        } else if (strstr(json, "\"t\":\"reboot\"")) {
            vTaskDelay(pdMS_TO_TICKS(50));
            esp_restart();
        }
    }
}

// Board-specific antenna selection, done before the radio starts.
static void antenna_init(void)
{
#if CONFIG_RID_XIAO_C6_EXT_ANTENNA
    const gpio_config_t io = {
        .pin_bit_mask = (1ULL << GPIO_NUM_3) | (1ULL << GPIO_NUM_14),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&io));
    ESP_ERROR_CHECK(gpio_set_level(GPIO_NUM_3, 0));   // RF switch on
    vTaskDelay(pdMS_TO_TICKS(100));
    ESP_ERROR_CHECK(gpio_set_level(GPIO_NUM_14, 1));  // U.FL
#endif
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
    send_hello();

    antenna_init();
    wifi_rx_start();
    ble_rx_start();

    xTaskCreate(cmd_task, "cmd", 3072, NULL, 4, NULL);

    int64_t next_stat = esp_timer_get_time();
    for (;;) {
        tracker_tick();
        int64_t now = esp_timer_get_time();
        if (now >= next_stat) {
            // fw/chip/board ride along so a bridge that missed `hello` (it was
            // still booting, or its `info` never got through) still learns them.
            proto_send("stat",
                       "\"up\":%lld,\"drones\":%d,\"rx\":{\"wifi_beacon\":%lu,\"wifi_nan\":%lu,"
                       "\"ble_legacy\":%lu,\"ble_lr\":%lu},\"raw\":{\"wifi_mgmt\":%lu,\"ble_adv\":%lu},"
                       "\"heap\":%lu,\"fw\":\"%s\",\"chip\":\"%s\",\"board\":\"%s\"",
                       now / 1000000, tracker_count(),
                       (unsigned long)tracker_rx_count(RID_SRC_WIFI_BEACON),
                       (unsigned long)tracker_rx_count(RID_SRC_WIFI_NAN),
                       (unsigned long)tracker_rx_count(RID_SRC_BLE_LEGACY),
                       (unsigned long)tracker_rx_count(RID_SRC_BLE_LR),
                       (unsigned long)wifi_rx_mgmt_count(), (unsigned long)ble_rx_adv_count(),
                       (unsigned long)esp_get_free_heap_size(),
                       esp_app_get_description()->version, CONFIG_IDF_TARGET, RID_BOARD);
            next_stat = now + 10 * 1000000;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
