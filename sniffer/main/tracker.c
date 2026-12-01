// SPDX-License-Identifier: Apache-2.0
#include "tracker.h"
#include "proto.h"

#include <stdarg.h>
#include <stdio.h>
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
    for (int i = 0; i < ODID_BASIC_ID_MAX_MESSAGES; i++) {
        if (uas->BasicIDValid[i]) {
            d->uas.BasicID[i] = uas->BasicID[i];
            d->uas.BasicIDValid[i] = 1;
        }
    }
    if (uas->LocationValid) {
        d->uas.Location = uas->Location;
        d->uas.LocationValid = 1;
    }
    if (uas->SelfIDValid) {
        d->uas.SelfID = uas->SelfID;
        d->uas.SelfIDValid = 1;
    }
    if (uas->SystemValid) {
        d->uas.System = uas->System;
        d->uas.SystemValid = 1;
    }
    if (uas->OperatorIDValid) {
        d->uas.OperatorID = uas->OperatorID;
        d->uas.OperatorIDValid = 1;
    }
    xSemaphoreGive(s_lock);
}


typedef struct {
    char *p;
    size_t left;
} sbuf_t;

static void sb_printf(sbuf_t *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void sb_printf(sbuf_t *b, const char *fmt, ...)
{
    if (b->left == 0) return;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b->p, b->left, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= b->left) {
        b->left = 0;  // truncated: proto_send will drop the frame
        return;
    }
    b->p += n;
    b->left -= n;
}

// Appends ,"name":"value" with JSON escaping; printable ASCII only.
static void sb_str(sbuf_t *b, const char *name, const char *val, size_t max)
{
    sb_printf(b, ",\"%s\":\"", name);
    for (size_t i = 0; i < max && val[i]; i++) {
        unsigned char c = (unsigned char)val[i];
        if (c == '"' || c == '\\') sb_printf(b, "\\%c", c);
        else if (c >= 0x20 && c < 0x7F) sb_printf(b, "%c", c);
    }
    sb_printf(b, "\"");
}

static void emit_drone(const drone_t *d, const char *key, int64_t now)
{
    static char body[PROTO_MAX_LINE];
    sbuf_t b = {body, sizeof(body)};
    const ODID_UAS_Data *u = &d->uas;

    sb_printf(&b, "\"key\":\"%s\",\"src\":\"%s\",\"rssi\":%d", key, rid_src_name[d->src], d->rssi);
    if (d->channel) sb_printf(&b, ",\"ch\":%u", d->channel);
    for (int i = 0; i < ODID_BASIC_ID_MAX_MESSAGES; i++) {
        if (u->BasicIDValid[i] && u->BasicID[i].UASID[0]) {
            sb_str(&b, "id", u->BasicID[i].UASID, ODID_ID_SIZE);
            sb_printf(&b, ",\"id_type\":%d,\"ua_type\":%d", u->BasicID[i].IDType, u->BasicID[i].UAType);
            break;
        }
    }
    if (u->LocationValid) {
        const ODID_Location_data *l = &u->Location;
        sb_printf(&b, ",\"status\":%d", l->Status);
        if (l->Latitude != 0 || l->Longitude != 0)
            sb_printf(&b, ",\"lat\":%.7f,\"lon\":%.7f", l->Latitude, l->Longitude);
        if (l->AltitudeGeo > -1000) sb_printf(&b, ",\"alt_geo\":%.1f", l->AltitudeGeo);
        if (l->AltitudeBaro > -1000) sb_printf(&b, ",\"alt_baro\":%.1f", l->AltitudeBaro);
        if (l->Height > -1000) sb_printf(&b, ",\"h\":%.1f,\"h_ref\":%d", l->Height, l->HeightType);
        if (l->SpeedHorizontal < 255) sb_printf(&b, ",\"spd\":%.2f", l->SpeedHorizontal);
        if (l->SpeedVertical < 63) sb_printf(&b, ",\"vspd\":%.1f", l->SpeedVertical);
        if (l->Direction <= 360) sb_printf(&b, ",\"hdg\":%.0f", l->Direction);
    }
    if (u->SystemValid) {
        const ODID_System_data *s = &u->System;
        if (s->OperatorLatitude != 0 || s->OperatorLongitude != 0)
            sb_printf(&b, ",\"op_lat\":%.7f,\"op_lon\":%.7f", s->OperatorLatitude, s->OperatorLongitude);
        if (s->OperatorAltitudeGeo > -1000) sb_printf(&b, ",\"op_alt\":%.1f", s->OperatorAltitudeGeo);
    }
    if (u->OperatorIDValid && u->OperatorID.OperatorId[0])
        sb_str(&b, "op_id", u->OperatorID.OperatorId, ODID_ID_SIZE);
    if (u->SelfIDValid && u->SelfID.Desc[0])
        sb_str(&b, "desc", u->SelfID.Desc, ODID_STR_SIZE);
    sb_printf(&b, ",\"age\":%.1f", (now - d->last_rx_us) / 1e6);

    if (b.left > 0) proto_send("drone", "%s", body);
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
            emit_drone(d, key, now);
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
