// SPDX-License-Identifier: Apache-2.0
// Round-trip tests: frames built with the opendroneid encoders must be decoded
// by our parsers. Build: see the CI workflow (host-tests job).
#include "rid_parse.h"
#include "odid_wifi.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static const char MAC[6] = {0x60, 0x60, 0x1F, 0x0A, 0x1B, 0x2C};

static void make_uas(ODID_UAS_Data *u)
{
    odid_initUasData(u);
    u->BasicID[0].UAType = ODID_UATYPE_HELICOPTER_OR_MULTIROTOR;
    u->BasicID[0].IDType = ODID_IDTYPE_SERIAL_NUMBER;
    strcpy(u->BasicID[0].UASID, "1581F5FKD229400002");
    u->BasicIDValid[0] = 1;
    odid_initLocationData(&u->Location);
    u->Location.Status = ODID_STATUS_AIRBORNE;
    u->Location.Latitude = 52.2297;
    u->Location.Longitude = 21.0122;
    u->Location.AltitudeGeo = 154.5f;
    u->Location.Height = 120.0f;
    u->Location.HeightType = ODID_HEIGHT_REF_OVER_GROUND;
    u->Location.SpeedHorizontal = 7.25f;
    u->Location.Direction = 270;
    u->LocationValid = 1;
    odid_initOperatorIDData(&u->OperatorID);
    strcpy(u->OperatorID.OperatorId, "POLabc123");
    u->OperatorIDValid = 1;
}

static void check_uas(const ODID_UAS_Data *u)
{
    assert(u->BasicIDValid[0]);
    assert(strcmp(u->BasicID[0].UASID, "1581F5FKD229400002") == 0);
    assert(u->LocationValid);
    assert(fabs(u->Location.Latitude - 52.2297) < 1e-6);
    assert(fabs(u->Location.Longitude - 21.0122) < 1e-6);
    assert(fabsf(u->Location.Height - 120.0f) < 1.0f);
    assert(u->OperatorIDValid);
    assert(strcmp(u->OperatorID.OperatorId, "POLabc123") == 0);
}

static void test_beacon(void)
{
    ODID_UAS_Data tx, rx;
    uint8_t frame[1024], mac[6];
    make_uas(&tx);
    int len = odid_wifi_build_message_pack_beacon_frame(&tx, MAC, "RID-TEST", 8, 100, 1, frame, sizeof(frame));
    assert(len > 0);
    assert(rid_parse_wifi_beacon(frame, (size_t)len, &rx, mac) == 0);
    assert(memcmp(mac, MAC, 6) == 0);
    check_uas(&rx);
    // Truncated frame must be rejected, not read past the end.
    assert(rid_parse_wifi_beacon(frame, (size_t)len - 30, &rx, mac) != 0);
    puts("beacon: ok");
}

static void test_nan(void)
{
    ODID_UAS_Data tx, rx;
    uint8_t frame[1024], mac[6];
    make_uas(&tx);
    int len = odid_wifi_build_message_pack_nan_action_frame(&tx, MAC, 1, frame, sizeof(frame));
    assert(len > 0);
    assert(rid_parse_wifi_nan(frame, (size_t)len, &rx, mac) == 0);
    assert(memcmp(mac, MAC, 6) == 0);
    check_uas(&rx);
    puts("nan: ok");
}

static void test_ble_legacy(void)
{
    ODID_UAS_Data tx, rx;
    make_uas(&tx);
    // BLE4 legacy: one AD structure filling all 31 bytes, single Location message
    uint8_t adv[31] = {0x1E, 0x16, 0xFA, 0xFF, 0x0D, 0x05};
    assert(encodeLocationMessage((ODID_Location_encoded *)(adv + 6), &tx.Location) == ODID_SUCCESS);
    assert(rid_parse_ble_adv(adv, sizeof(adv), &rx) == 0);
    assert(rx.LocationValid && !rx.BasicIDValid[0]);
    assert(fabs(rx.Location.Latitude - 52.2297) < 1e-6);
    puts("ble legacy: ok");
}

static void test_ble_pack(void)
{
    ODID_UAS_Data tx, rx;
    make_uas(&tx);
    // BLE5 extended advertising: service data with a message pack
    uint8_t adv[300] = {0};
    uint8_t pack[256];
    int plen = odid_message_build_pack(&tx, pack, sizeof(pack));
    assert(plen > 0);
    adv[0] = (uint8_t)(1 + 2 + 1 + 1 + plen);
    adv[1] = 0x16; adv[2] = 0xFA; adv[3] = 0xFF; adv[4] = 0x0D; adv[5] = 0x07;
    memcpy(adv + 6, pack, (size_t)plen);
    assert(rid_parse_ble_adv(adv, (size_t)(6 + plen), &rx) == 0);
    check_uas(&rx);
    // Unrelated service data must be ignored.
    uint8_t other[] = {0x05, 0x16, 0x0F, 0x18, 0x55, 0x00};
    assert(rid_parse_ble_adv(other, sizeof(other), &rx) != 0);
    puts("ble pack: ok");
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    test_beacon();
    test_nan();
    test_ble_legacy();
    test_ble_pack();
    puts("parse: all tests passed");
    return 0;
}
