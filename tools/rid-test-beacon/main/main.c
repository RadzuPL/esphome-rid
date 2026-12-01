// SPDX-License-Identifier: Apache-2.0
// rid-test-beacon: transmits a FAKE drone over Direct Remote ID for bench
// testing the esphome-rid sniffer. Wi-Fi beacon, Wi-Fi NAN, BLE 4 legacy and
// BLE 5 Long Range (Coded PHY). Low power, clearly marked as a test.
//
// Not a compliant Remote ID transmitter. Do not fly it, do not use it outdoors.
#include <inttypes.h>
#include <math.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "nvs_flash.h"
#include "opendroneid.h"
#include "odid_wifi.h"  // needs opendroneid.h first

static const char *TAG = "rid_tb";

#define UAS_ID "TEST-ESPHOME-RID-01"
#define OPERATOR_ID "TEST-OPERATOR"
#define BLE_LEGACY_INSTANCE 0
#define BLE_CODED_INSTANCE 1

static ODID_UAS_Data s_uas;
static SemaphoreHandle_t s_lock;
static volatile bool s_ble_ready;
static uint8_t s_mac[6];

// --- Fake flight ---------------------------------------------------------

static void fill_static(void)
{
    odid_initUasData(&s_uas);
    s_uas.BasicID[0].UAType = ODID_UATYPE_HELICOPTER_OR_MULTIROTOR;
    s_uas.BasicID[0].IDType = ODID_IDTYPE_SERIAL_NUMBER;
    strncpy(s_uas.BasicID[0].UASID, UAS_ID, ODID_ID_SIZE);
    s_uas.BasicIDValid[0] = 1;

    s_uas.SelfID.DescType = ODID_DESC_TYPE_TEXT;
    strncpy(s_uas.SelfID.Desc, "esphome-rid bench test", ODID_STR_SIZE);
    s_uas.SelfIDValid = 1;

    s_uas.OperatorID.OperatorIdType = ODID_OPERATOR_ID;
    strncpy(s_uas.OperatorID.OperatorId, OPERATOR_ID, ODID_ID_SIZE);
    s_uas.OperatorIDValid = 1;

    s_uas.System.OperatorLocationType = ODID_OPERATOR_LOCATION_TYPE_TAKEOFF;
    s_uas.System.ClassificationType = ODID_CLASSIFICATION_TYPE_EU;
    s_uas.System.CategoryEU = ODID_CATEGORY_EU_OPEN;
    s_uas.System.ClassEU = ODID_CLASS_EU_CLASS_1;
    s_uas.System.OperatorLatitude = CONFIG_RIDTB_CENTER_LAT_E7 / 1e7;
    s_uas.System.OperatorLongitude = CONFIG_RIDTB_CENTER_LON_E7 / 1e7;
    s_uas.System.OperatorAltitudeGeo = 100.0f;
    s_uas.System.AreaCount = 1;
    s_uas.SystemValid = 1;
}

static void update_location(void)
{
    const double lat0 = CONFIG_RIDTB_CENTER_LAT_E7 / 1e7, lon0 = CONFIG_RIDTB_CENTER_LON_E7 / 1e7;
    const double r = CONFIG_RIDTB_RADIUS_M, period_s = 60.0;
    double t = esp_timer_get_time() / 1e6;
    double a = 2 * M_PI * fmod(t, period_s) / period_s;
    double dlat = (r * cos(a)) / 111320.0;
    double dlon = (r * sin(a)) / (111320.0 * cos(lat0 * M_PI / 180.0));

    xSemaphoreTake(s_lock, portMAX_DELAY);
    ODID_Location_data *l = &s_uas.Location;
    odid_initLocationData(l);
    l->Status = ODID_STATUS_AIRBORNE;
    l->Latitude = lat0 + dlat;
    l->Longitude = lon0 + dlon;
    l->AltitudeGeo = 130.0f;
    l->AltitudeBaro = 128.0f;
    l->HeightType = ODID_HEIGHT_REF_OVER_TAKEOFF;
    l->Height = 30.0f;
    l->SpeedHorizontal = (float)(2 * M_PI * r / period_s);
    l->SpeedVertical = 0;
    l->Direction = (float)fmod(a * 180.0 / M_PI + 90.0, 360.0);
    l->TimeStamp = (float)fmod(t, 3600.0);
    s_uas.LocationValid = 1;
    xSemaphoreGive(s_lock);
}

// --- Wi-Fi ---------------------------------------------------------------

static void wifi_start(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_channel(CONFIG_RIDTB_WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE));
    ESP_ERROR_CHECK(esp_wifi_set_max_tx_power(CONFIG_RIDTB_TX_POWER_QDBM));
    ESP_ERROR_CHECK(esp_wifi_get_mac(WIFI_IF_STA, s_mac));
}

// Logs the first failure and then every 100th, so a broken setup is visible
// without flooding the console at 2 frames per 500 ms.
static void send_frame(const char *what, const uint8_t *frame, int len, uint32_t *fails)
{
    esp_err_t err = len > 0 ? esp_wifi_80211_tx(WIFI_IF_STA, frame, len, true) : ESP_ERR_INVALID_SIZE;
    if (err != ESP_OK && ((*fails)++ % 100) == 0) {
        ESP_LOGW(TAG, "%s: %s (len %d, %" PRIu32 " failures so far)", what,
                 len > 0 ? esp_err_to_name(err) : "frame build failed", len, *fails);
    }
}

static void wifi_task(void *arg)
{
    static uint8_t frame[1024];
    uint8_t counter = 0;
    uint32_t beacon_fails = 0, nan_fails = 0;
    for (;;) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        int len = odid_wifi_build_message_pack_beacon_frame(&s_uas, (const char *)s_mac, "RID-TEST", 8,
                                                            500, counter, frame, sizeof(frame));
        xSemaphoreGive(s_lock);
        send_frame("beacon", frame, len, &beacon_fails);

        xSemaphoreTake(s_lock, portMAX_DELAY);
        len = odid_wifi_build_message_pack_nan_action_frame(&s_uas, (const char *)s_mac, counter, frame,
                                                            sizeof(frame));
        xSemaphoreGive(s_lock);
        send_frame("nan", frame, len, &nan_fails);

        counter++;
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

// --- BLE -----------------------------------------------------------------

#if CONFIG_BT_NIMBLE_EXT_ADV
static int adv_set_data(int instance, const uint8_t *data, size_t len)
{
    struct os_mbuf *m = os_msys_get_pkthdr(len, 0);
    if (!m) return BLE_HS_ENOMEM;
    if (os_mbuf_append(m, data, len) != 0) {
        os_mbuf_free_chain(m);
        return BLE_HS_ENOMEM;
    }
    return ble_gap_ext_adv_set_data(instance, m);
}

static void ble_configure(void)
{
    struct ble_gap_ext_adv_params p;

    memset(&p, 0, sizeof(p));  // BLE 4 legacy, non-connectable
    p.legacy_pdu = 1;
    p.own_addr_type = BLE_OWN_ADDR_PUBLIC;
    p.primary_phy = BLE_HCI_LE_PHY_1M;
    p.secondary_phy = BLE_HCI_LE_PHY_1M;
    p.itvl_min = p.itvl_max = BLE_GAP_ADV_ITVL_MS(100);
    p.sid = BLE_LEGACY_INSTANCE;
    p.tx_power = 127;
    ESP_ERROR_CHECK(ble_gap_ext_adv_configure(BLE_LEGACY_INSTANCE, &p, NULL, NULL, NULL));

    memset(&p, 0, sizeof(p));  // BLE 5 Long Range: extended, Coded PHY
    p.own_addr_type = BLE_OWN_ADDR_PUBLIC;
    p.primary_phy = BLE_HCI_LE_PHY_CODED;
    p.secondary_phy = BLE_HCI_LE_PHY_CODED;
    p.itvl_min = p.itvl_max = BLE_GAP_ADV_ITVL_MS(300);
    p.sid = BLE_CODED_INSTANCE;
    p.tx_power = 127;
    ESP_ERROR_CHECK(ble_gap_ext_adv_configure(BLE_CODED_INSTANCE, &p, NULL, NULL, NULL));
}

static void legacy_update(const uint8_t *adv, size_t len)
{
    ble_gap_ext_adv_stop(BLE_LEGACY_INSTANCE);
    if (adv_set_data(BLE_LEGACY_INSTANCE, adv, len) == 0)
        ble_gap_ext_adv_start(BLE_LEGACY_INSTANCE, 0, 0);
}

static void coded_update(const uint8_t *ext, size_t len)
{
    ble_gap_ext_adv_stop(BLE_CODED_INSTANCE);
    if (adv_set_data(BLE_CODED_INSTANCE, ext, len) == 0)
        ble_gap_ext_adv_start(BLE_CODED_INSTANCE, 0, 0);
}
#else
// Chip without BLE 5 (classic ESP32): BLE 4 legacy advertising only.
static void ble_configure(void) {}

static void legacy_update(const uint8_t *adv, size_t len)
{
    ble_gap_adv_stop();
    if (ble_gap_adv_set_data(adv, len) == 0) {
        struct ble_gap_adv_params p = {
            .conn_mode = BLE_GAP_CONN_MODE_NON,
            .disc_mode = BLE_GAP_DISC_MODE_NON,
            .itvl_min = BLE_GAP_ADV_ITVL_MS(100),
            .itvl_max = BLE_GAP_ADV_ITVL_MS(100),
        };
        ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, NULL, BLE_HS_FOREVER, &p, NULL, NULL);
    }
}

static void coded_update(const uint8_t *ext, size_t len)
{
    (void)ext;
    (void)len;
}
#endif

static void ble_on_sync(void)
{
    ble_configure();
    s_ble_ready = true;
}

static void ble_host_task(void *param)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static void ble_task(void *arg)
{
    uint8_t counter = 0, which = 0;
    while (!s_ble_ready) vTaskDelay(pdMS_TO_TICKS(100));
    for (;;) {
        // Legacy: one 25-byte message per advert, rotating through the types.
        uint8_t adv[31] = {0x1E, 0x16, 0xFA, 0xFF, 0x0D, counter};
        xSemaphoreTake(s_lock, portMAX_DELAY);
        switch (which) {
        case 0: encodeBasicIDMessage((ODID_BasicID_encoded *)(adv + 6), &s_uas.BasicID[0]); break;
        case 1: encodeLocationMessage((ODID_Location_encoded *)(adv + 6), &s_uas.Location); break;
        case 2: encodeSystemMessage((ODID_System_encoded *)(adv + 6), &s_uas.System); break;
        default: encodeOperatorIDMessage((ODID_OperatorID_encoded *)(adv + 6), &s_uas.OperatorID); break;
        }
        xSemaphoreGive(s_lock);
        legacy_update(adv, sizeof(adv));

        // Long Range: the whole message pack in one extended advert, once per cycle.
        if (which == 0) {
            uint8_t ext[251] = {0, 0x16, 0xFA, 0xFF, 0x0D, counter};
            xSemaphoreTake(s_lock, portMAX_DELAY);
            int plen = odid_message_build_pack(&s_uas, ext + 6, sizeof(ext) - 6);
            xSemaphoreGive(s_lock);
            if (plen > 0) {
                ext[0] = (uint8_t)(5 + plen);
                coded_update(ext, 6 + plen);
            }
        }

        which = (which + 1) % 4;
        counter++;
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}

static void ble_start(void)
{
    ESP_ERROR_CHECK(nimble_port_init());
    ble_hs_cfg.sync_cb = ble_on_sync;
    nimble_port_freertos_init(ble_host_task);
}

// --- main ----------------------------------------------------------------

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    s_lock = xSemaphoreCreateMutex();
    fill_static();
    update_location();
    wifi_start();
    ble_start();
    xTaskCreate(wifi_task, "rid_wifi", 4096, NULL, 5, NULL);
    xTaskCreate(ble_task, "rid_ble", 4096, NULL, 5, NULL);

    ESP_LOGW(TAG, "FAKE Remote ID test transmitter running: id %s, Wi-Fi ch %d, MAC " MACSTR,
             UAS_ID, CONFIG_RIDTB_WIFI_CHANNEL, MAC2STR(s_mac));
    for (;;) {
        update_location();
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
