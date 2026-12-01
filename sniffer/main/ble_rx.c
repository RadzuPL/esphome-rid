// SPDX-License-Identifier: Apache-2.0
#include "ble_rx.h"
#include "tracker.h"

// TODO(ble): NimBLE host init, ble_gap_ext_disc() passive on 1M + Coded,
//   filter AD type 0x16 with UUID 0xFFFA and app code 0x0D, decode with
//   odid_message_process_pack() / decodeOpenDroneID(), then tracker_update()
//   with RID_SRC_BLE_LEGACY or RID_SRC_BLE_LR depending on PHY.

void ble_rx_start(void)
{
}
