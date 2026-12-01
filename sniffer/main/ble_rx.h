// SPDX-License-Identifier: Apache-2.0
#pragma once
// BLE observer: legacy (1M) and extended advertising on 1M + Coded PHY, service data UUID 0xFFFA.
#include <stdint.h>
void ble_rx_start(void);
// Complete advertising reports seen by the scanner, Remote ID or not.
uint32_t ble_rx_adv_count(void);
