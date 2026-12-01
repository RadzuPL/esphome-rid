// SPDX-License-Identifier: Apache-2.0
#include "tracker.h"
#include "proto.h"

#include <string.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define MAX_DRONES 32
#define EMIT_PERIOD_US (1000 * 1000)
#define LOST_AFTER_US (60 * 1000 * 1000)

const char *const rid_src_name[RID_SRC_COUNT] = {
    "wifi_beacon", "wifi_nan", "ble_legacy", "ble_lr",
};

typedef struct {
    bool used;
    uint8_t mac[6];
    rid_src_t src;
    int8_t rssi;
    uint8_t channel;
    int64_t last_rx_us;
    int64_t last_emit_us;
    ODID_UAS_Data uas;  // merged; *Valid flags tell which parts we have
} drone_t;

static drone_t s_drones[MAX_DRONES];
static uint32_t s_rx[RID_SRC_COUNT];
static SemaphoreHandle_t s_lock;

void tracker_init(void)
{
    s_lock = xSemaphoreCreateMutex();
}

static drone_t *find_or_alloc(const uint8_t mac[6])
{
    drone_t *free_slot = NULL, *oldest = NULL;
    for (int i = 0; i < MAX_DRONES; i++) {
        drone_t *d = &s_drones[i];
        if (d->used && memcmp(d->mac, mac, 6) == 0) return d;
        if (!d->used && !free_slot) free_slot = d;
        if (d->used && (!oldest || d->last_rx_us < oldest->last_rx_us)) oldest = d;
    }
    drone_t *d = free_slot ? free_slot : oldest;
    memset(d, 0, sizeof(*d));
    d->used = true;
    memcpy(d->mac, mac, 6);
    return d;
}

void tracker_update(const uint8_t mac[6], rid_src_t src, int8_t rssi, uint8_t channel,
                    const ODID_UAS_Data *uas)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_rx[src]++;
    drone_t *d = find_or_alloc(mac);
    d->src = src;
    d->rssi = rssi;
    d->channel = channel;
    d->last_rx_us = esp_timer_get_time();
    // TODO(merge): copy only the parts marked valid in `uas`
    // (BasicID[], Location, SelfID, System, OperatorID) into d->uas.
    (void)uas;
    xSemaphoreGive(s_lock);
}

void tracker_tick(void)
{
    int64_t now = esp_timer_get_time();
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < MAX_DRONES; i++) {
        drone_t *d = &s_drones[i];
        if (!d->used) continue;
        char key[13];
        snprintf(key, sizeof(key), "%02x%02x%02x%02x%02x%02x",
                 d->mac[0], d->mac[1], d->mac[2], d->mac[3], d->mac[4], d->mac[5]);
        if (now - d->last_rx_us > LOST_AFTER_US) {
            proto_send("lost", "\"key\":\"%s\"", key);
            d->used = false;
            continue;
        }
        if (now - d->last_emit_us >= EMIT_PERIOD_US && d->last_rx_us > d->last_emit_us) {
            // TODO(emit): add id/location/system/operator fields from d->uas.
            proto_send("drone", "\"key\":\"%s\",\"src\":\"%s\",\"rssi\":%d,\"ch\":%u,\"age\":%.1f",
                       key, rid_src_name[d->src], d->rssi, d->channel,
                       (now - d->last_rx_us) / 1e6);
            d->last_emit_us = now;
        }
    }
    xSemaphoreGive(s_lock);
}

int tracker_count(void)
{
    int n = 0;
    for (int i = 0; i < MAX_DRONES; i++) n += s_drones[i].used;
    return n;
}

uint32_t tracker_rx_count(rid_src_t src)
{
    return s_rx[src];
}
