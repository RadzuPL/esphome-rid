// SPDX-License-Identifier: Apache-2.0
#include "rid_parse.h"

#include <string.h>
#include "odid_wifi.h"

#define MGMT_HDR_LEN 24
#define BEACON_FIXED_LEN 12  // timestamp(8) + interval(2) + capability(2)
#define FC_TYPE_SUBTYPE_MASK 0x00FC
#define FC_BEACON 0x0080

int rid_parse_wifi_beacon(const uint8_t *frame, size_t len, ODID_UAS_Data *uas, uint8_t mac[6])
{
    if (len < MGMT_HDR_LEN + BEACON_FIXED_LEN) return -1;
    if (((frame[0] | (frame[1] << 8)) & FC_TYPE_SUBTYPE_MASK) != FC_BEACON) return -1;
    size_t off = MGMT_HDR_LEN + BEACON_FIXED_LEN;
    while (off + 2 <= len) {
        uint8_t id = frame[off], ie_len = frame[off + 1];
        const uint8_t *ie = frame + off + 2;
        if (off + 2 + ie_len > len) return -1;
        // OUI(3) + type(1) + message counter(1) + message pack
        if (id == 0xDD && ie_len > 5 && ie[0] == 0xFA && ie[1] == 0x0B && ie[2] == 0xBC && ie[3] == 0x0D) {
            if (odid_message_process_pack(uas, ie + 5, ie_len - 5) <= 0) return -1;
            memcpy(mac, frame + 10, 6);  // SA
            return 0;
        }
        off += 2 + ie_len;
    }
    return -1;
}

int rid_parse_wifi_nan(const uint8_t *frame, size_t len, ODID_UAS_Data *uas, uint8_t mac[6])
{
    char m[6];
    if (odid_wifi_receive_message_pack_nan_action_frame(uas, m, frame, len) != 0) return -1;
    memcpy(mac, m, 6);
    return 0;
}

int rid_parse_ble_adv(const uint8_t *data, size_t len, ODID_UAS_Data *uas)
{
    size_t off = 0;
    while (off + 1 < len) {
        uint8_t ad_len = data[off];
        if (ad_len == 0 || off + 1 + ad_len > len) return -1;
        const uint8_t *ad = data + off + 1;  // ad[0] = AD type
        // 0x16 service data: UUID 0xFFFA (LE), app code 0x0D, counter, message (or pack)
        if (ad[0] == 0x16 && ad_len >= 1 + 2 + 1 + 1 + ODID_MESSAGE_SIZE &&
            ad[1] == 0xFA && ad[2] == 0xFF && ad[3] == 0x0D) {
            odid_initUasData(uas);
            return decodeOpenDroneID(uas, ad + 5) == ODID_MESSAGETYPE_INVALID ? -1 : 0;
        }
        off += 1 + ad_len;
    }
    return -1;
}
