// SPDX-License-Identifier: Apache-2.0
#include "wifi_rx.h"
#include "tracker.h"

#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"

// TODO(wifi): promiscuous callback with management-frame filter,
//   - NAN action frames -> odid_wifi_receive_message_pack_nan_action_frame()
//   - beacons with vendor IE FA:0B:BC type 0x0D -> odid_message_process_pack()
//   then tracker_update(). Channel plan: dwell mostly on ch 6, visit 1/11.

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
}
