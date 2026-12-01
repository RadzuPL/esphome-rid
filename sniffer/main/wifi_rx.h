// SPDX-License-Identifier: Apache-2.0
#pragma once
// Wi-Fi promiscuous receiver: beacon (vendor IE OUI FA:0B:BC) and NAN action frames.
#include <stdint.h>
void wifi_rx_start(void);
// Management frames seen by the promiscuous callback, Remote ID or not.
uint32_t wifi_rx_mgmt_count(void);
