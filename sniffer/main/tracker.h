// SPDX-License-Identifier: Apache-2.0
// Per-drone aggregation of Remote ID messages.
#pragma once

#include <stdint.h>
#include "opendroneid.h"

typedef enum {
    RID_SRC_WIFI_BEACON = 0,
    RID_SRC_WIFI_NAN,
    RID_SRC_BLE_LEGACY,
    RID_SRC_BLE_LR,
    RID_SRC_COUNT,
} rid_src_t;

extern const char *const rid_src_name[RID_SRC_COUNT];

void tracker_init(void);
// Merge decoded data from one received frame.
void tracker_update(const uint8_t mac[6], rid_src_t src, int8_t rssi, uint8_t channel,
                    const ODID_UAS_Data *uas);
// Called periodically: emits `drone` (max 1 Hz each) and `lost` frames.
void tracker_tick(void);
int tracker_count(void);
uint32_t tracker_rx_count(rid_src_t src);
