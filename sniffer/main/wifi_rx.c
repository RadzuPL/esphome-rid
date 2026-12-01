// SPDX-License-Identifier: Apache-2.0
// Wi-Fi Remote ID receiver: promiscuous mode, management frames only.
//   - NAN service discovery action frames (ASTM F3411 Wi-Fi NAN)
//   - Beacons carrying the vendor IE OUI FA:0B:BC, type 0x0D (Wi-Fi Beacon)
#include "wifi_rx.h"
#include "tracker.h"

#include <stdatomic.h>
#include <string.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "rid_parse.h"

static const char *TAG = "wifi_rx";

// Channel plan. NAN Remote ID lives on channel 6; beacon Remote ID can be on
// any channel, so the other channels get short visits.
static const uint8_t CHANNEL_PLAN[] = {6, 1, 6, 11};
static const uint32_t DWELL_MS[] = {300, 100, 300, 100};

static volatile uint8_t s_channel = 6;

#define FC_TYPE_SUBTYPE_MASK 0x00FC
#define FC_BEACON 0x0080
#define FC_ACTION 0x00D0

static atomic_uint_fast32_t s_mgmt;  // single writer, read by app_main

uint32_t wifi_rx_mgmt_count(void) { return (uint32_t)atomic_load_explicit(&s_mgmt, memory_order_relaxed); }

static void promisc_cb(void *buf, wifi_promiscuous_pkt_type_t type)
{
    if (type != WIFI_PKT_MGMT) return;
    atomic_fetch_add_explicit(&s_mgmt, 1, memory_order_relaxed);
    const wifi_promiscuous_pkt_t *pkt = buf;
    const uint8_t *frame = pkt->payload;
    size_t len = pkt->rx_ctrl.sig_len;
    if (len > 4) len -= 4;  // FCS
    if (len < 24) return;
    static ODID_UAS_Data uas;  // Wi-Fi task only
    uint8_t mac[6];
    uint16_t fc = frame[0] | (frame[1] << 8);
    switch (fc & FC_TYPE_SUBTYPE_MASK) {
    case FC_BEACON:
        if (rid_parse_wifi_beacon(frame, len, &uas, mac) == 0)
            tracker_update(mac, RID_SRC_WIFI_BEACON, pkt->rx_ctrl.rssi, s_channel, &uas);
        break;
    case FC_ACTION:
        if (rid_parse_wifi_nan(frame, len, &uas, mac) == 0)
            tracker_update(mac, RID_SRC_WIFI_NAN, pkt->rx_ctrl.rssi, s_channel, &uas);
        break;
    default:
        break;
    }
}

static void hop_task(void *arg)
{
    size_t i = 0;
    for (;;) {
        esp_err_t err = esp_wifi_set_channel(CHANNEL_PLAN[i], WIFI_SECOND_CHAN_NONE);
        if (err == ESP_OK) {
            s_channel = CHANNEL_PLAN[i];
        } else {
            ESP_LOGW(TAG, "set_channel(%u) failed: %s", CHANNEL_PLAN[i], esp_err_to_name(err));
        }
        vTaskDelay(pdMS_TO_TICKS(DWELL_MS[i]));
        i = (i + 1) % (sizeof(CHANNEL_PLAN) / sizeof(CHANNEL_PLAN[0]));
    }
}

void wifi_rx_start(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_NULL));
    ESP_ERROR_CHECK(esp_wifi_start());
    // Receive-only. The sniffer never associates with any network.
    const wifi_promiscuous_filter_t filter = {.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT};
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous_filter(&filter));
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous_rx_cb(promisc_cb));
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous(true));
    xTaskCreate(hop_task, "wifi_hop", 2048, NULL, 5, NULL);
    ESP_LOGI(TAG, "promiscuous RX started");
}
