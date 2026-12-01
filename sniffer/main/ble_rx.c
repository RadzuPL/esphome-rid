// SPDX-License-Identifier: Apache-2.0
// BLE Remote ID receiver: passive extended scan on 1M (legacy + extended)
// and Coded PHY (Long Range). Service data UUID 0xFFFA, app code 0x0D.
#include "ble_rx.h"
#include "tracker.h"

#include <stdatomic.h>

#include "esp_log.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "rid_parse.h"

static const char *TAG = "ble_rx";

static void handle_adv(const ble_addr_t *addr, int8_t rssi, rid_src_t src, const uint8_t *data, uint8_t len)
{
    static ODID_UAS_Data uas;  // NimBLE host task only
    if (rid_parse_ble_adv(data, len, &uas) != 0) return;
    // NimBLE stores the address little-endian; report it MSB first.
    uint8_t mac[6];
    for (int i = 0; i < 6; i++) mac[i] = addr->val[5 - i];
    tracker_update(mac, src, rssi, 0, &uas);
}

static atomic_uint_fast32_t s_adv;  // single writer, read by app_main

uint32_t ble_rx_adv_count(void) { return (uint32_t)atomic_load_explicit(&s_adv, memory_order_relaxed); }

static int gap_event(struct ble_gap_event *event, void *arg)
{
    if (event->type == BLE_GAP_EVENT_EXT_DISC) {
        const struct ble_gap_ext_disc_desc *d = &event->ext_disc;
        if (d->data_status != BLE_GAP_EXT_ADV_DATA_STATUS_COMPLETE) return 0;
        atomic_fetch_add_explicit(&s_adv, 1, memory_order_relaxed);
        bool legacy = d->props & BLE_HCI_ADV_LEGACY_MASK;
        rid_src_t src = legacy ? RID_SRC_BLE_LEGACY : RID_SRC_BLE_LR;
        // Extended advertising on 1M PHY is BLE5 but not Long Range; count it
        // with legacy unless the primary PHY is Coded.
        if (!legacy && d->prim_phy != BLE_HCI_LE_PHY_CODED) src = RID_SRC_BLE_LEGACY;
        handle_adv(&d->addr, d->rssi, src, d->data, d->length_data);
    }
    return 0;
}

static void on_sync(void)
{
    // Passive, no duplicate filtering (each advert carries new data).
    const struct ble_gap_ext_disc_params uncoded = {.itvl = 0x50, .window = 0x30, .passive = 1};
    const struct ble_gap_ext_disc_params coded = {.itvl = 0x50, .window = 0x30, .passive = 1};
    int rc = ble_gap_ext_disc(BLE_OWN_ADDR_PUBLIC, 0, 0, 0, 0, 0, &uncoded, &coded, gap_event, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_ext_disc failed: %d", rc);
    }
}

static void host_task(void *param)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void ble_rx_start(void)
{
    ESP_ERROR_CHECK(nimble_port_init());
    ble_hs_cfg.sync_cb = on_sync;
    nimble_port_freertos_init(host_task);
}
