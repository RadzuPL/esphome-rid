// SPDX-License-Identifier: Apache-2.0
// Platform-independent Remote ID frame parsers (unit-tested on the host).
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "opendroneid.h"

// 802.11 beacon (without FCS) with the ASD-STAN vendor IE (OUI FA:0B:BC, type 0x0D).
// On success fills `uas` and the transmitter address `mac` and returns 0.
int rid_parse_wifi_beacon(const uint8_t *frame, size_t len, ODID_UAS_Data *uas, uint8_t mac[6]);

// 802.11 NAN service discovery action frame (without FCS).
int rid_parse_wifi_nan(const uint8_t *frame, size_t len, ODID_UAS_Data *uas, uint8_t mac[6]);

// BLE advertising data (AD structures). Looks for service data UUID 0xFFFA,
// app code 0x0D. Returns 0 on success.
int rid_parse_ble_adv(const uint8_t *data, size_t len, ODID_UAS_Data *uas);
