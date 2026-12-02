// SPDX-License-Identifier: Apache-2.0
// rid-test-beacon: transmits a FAKE drone over Direct Remote ID for bench
// testing the esphome-rid sniffer. Wi-Fi beacon, Wi-Fi NAN, BLE 4 legacy and
// BLE 5 Long Range (Coded PHY). Low power, clearly marked as a test.
//
// Not a compliant Remote ID transmitter. Do not fly it, do not use it outdoors.
#include <inttypes.h>
#include <math.h>
#include <string.h>

#include <stdio.h>
#include <stdlib.h>

#include "driver/uart.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "soc/soc_caps.h"
#if SOC_USB_SERIAL_JTAG_SUPPORTED
#include "driver/usb_serial_jtag.h"
#endif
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

// --- Circle center ---------------------------------------------------------
//
// Default: CONFIG_RIDTB_CENTER_* (0/0 in the released images). To fly the
// fake drone near you without putting your coordinates in any repository or
// image, send one line over the board's USB serial port:
//
//   pos <lat> <lon> [distance_m]
//
// The beacon moves that point `distance_m` (default 500 m) in a random
// direction and stores only the result in NVS. The point you typed is never
// stored or transmitted. `pos clear` returns to the built-in center.

#define NVS_NS "rid_tb"
static double s_lat0 = CONFIG_RIDTB_CENTER_LAT_E7 / 1e7;
static double s_lon0 = CONFIG_RIDTB_CENTER_LON_E7 / 1e7;

static void load_center(void)
{
    nvs_handle_t h;
    int64_t lat, lon;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK)
        return;
    if (nvs_get_i64(h, "lat_e9", &lat) == ESP_OK && nvs_get_i64(h, "lon_e9", &lon) == ESP_OK) {
        s_lat0 = lat / 1e9;
        s_lon0 = lon / 1e9;
        ESP_LOGI(TAG, "Circle center from NVS (set with `pos`)");
    }
    nvs_close(h);
}

static bool save_center(bool clear, double lat, double lon)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK)
        return false;
    esp_err_t err;
    if (clear) {
        err = nvs_erase_all(h);
    } else {
        err = nvs_set_i64(h, "lat_e9", (int64_t)llround(lat * 1e9));
        if (err == ESP_OK)
            err = nvs_set_i64(h, "lon_e9", (int64_t)llround(lon * 1e9));
    }
    if (err == ESP_OK)
        err = nvs_commit(h);
    nvs_close(h);
    return err == ESP_OK;
}

static void set_center(double lat, double lon)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_lat0 = lat;
    s_lon0 = lon;
    xSemaphoreGive(s_lock);
}

static void handle_line(char *line)
{
    double lat, lon, dist = 500;
    char cmd[8], arg[8];
    if (sscanf(line, "%7s", cmd) != 1 || strcmp(cmd, "pos") != 0)
        return;
    if (sscanf(line, "%*s %7s", arg) == 1 && strcmp(arg, "clear") == 0) {
        if (!save_center(true, 0, 0)) {
            printf("\npos: clearing NVS failed\n");
            return;
        }
        set_center(CONFIG_RIDTB_CENTER_LAT_E7 / 1e7, CONFIG_RIDTB_CENTER_LON_E7 / 1e7);
        printf("\npos: cleared, back to the built-in center\n");
        return;
    }
    int n = sscanf(line, "%*s %lf %lf %lf", &lat, &lon, &dist);
    if (n < 2 || lat < -85 || lat > 85 || lon < -180 || lon > 180 || dist < 0 || dist > 5000) {
        printf("\npos: usage `pos <lat> <lon> [distance_m]`, e.g. `pos 52.2297 21.0122`\n");
        return;
    }
    // Uniform random bearing from the hardware RNG, chosen once and stored.
    double b = 2 * M_PI * (esp_random() / 4294967296.0);
    double nlat = lat + dist * cos(b) / 111320.0;
    double nlon = lon + dist * sin(b) / (111320.0 * cos(lat * M_PI / 180.0));
    if (!save_center(false, nlat, nlon)) {
        printf("\npos: saving to NVS failed\n");
        return;
    }
    set_center(nlat, nlon);
    printf("\npos: saved. The fake drone now circles %.0f m from that point, in a random direction.\n", dist);
}

static void feed(char *buf, size_t *len, const uint8_t *data, int n)
{
    for (int i = 0; i < n; i++) {
        char c = (char)data[i];
        if (c == '\r' || c == '\n') {
            buf[*len] = '\0';
            if (*len > 0)
                handle_line(buf);
            *len = 0;
        } else if (*len < 95) {
            buf[(*len)++] = c;
        }
    }
}

// Reads commands from UART0 (boards with a USB-UART chip) and, where the chip
// has one, the built-in USB Serial/JTAG port (boards with native USB).
static void console_task(void *arg)
{
    char ubuf[96], jbuf[96];
    size_t ulen = 0, jlen = 0;
    uint8_t data[64];
    bool uart_ok = uart_driver_install(UART_NUM_0, 256, 0, 0, NULL, 0) == ESP_OK;
#if SOC_USB_SERIAL_JTAG_SUPPORTED
    usb_serial_jtag_driver_config_t jcfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    bool jtag_ok = usb_serial_jtag_driver_install(&jcfg) == ESP_OK;
#endif
    for (;;) {
        if (uart_ok) {
            int n = uart_read_bytes(UART_NUM_0, data, sizeof(data), pdMS_TO_TICKS(20));
            if (n > 0)
                feed(ubuf, &ulen, data, n);
        }
#if SOC_USB_SERIAL_JTAG_SUPPORTED
        if (jtag_ok) {
            int n = usb_serial_jtag_read_bytes(data, sizeof(data), pdMS_TO_TICKS(20));
            if (n > 0)
                feed(jbuf, &jlen, data, n);
        }
#endif
        if (!uart_ok)
            vTaskDelay(pdMS_TO_TICKS(20));
    }
}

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
    s_uas.System.OperatorLatitude = s_lat0;
    s_uas.System.OperatorLongitude = s_lon0;
    s_uas.System.OperatorAltitudeGeo = 100.0f;
    s_uas.System.AreaCount = 1;
    s_uas.SystemValid = 1;
}

static void update_location(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const double lat0 = s_lat0, lon0 = s_lon0;
    xSemaphoreGive(s_lock);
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
    // The operator stands at the circle center (moves with `pos`).
    s_uas.System.OperatorLatitude = lat0;
    s_uas.System.OperatorLongitude = lon0;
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
    load_center();
    fill_static();
    update_location();
    wifi_start();
    ble_start();
    xTaskCreate(wifi_task, "rid_wifi", 4096, NULL, 5, NULL);
    xTaskCreate(ble_task, "rid_ble", 4096, NULL, 5, NULL);
    xTaskCreate(console_task, "rid_console", 4096, NULL, 2, NULL);

    ESP_LOGW(TAG, "FAKE Remote ID test transmitter running: id %s, Wi-Fi ch %d, MAC " MACSTR,
             UAS_ID, CONFIG_RIDTB_WIFI_CHANNEL, MAC2STR(s_mac));
    for (;;) {
        update_location();
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
