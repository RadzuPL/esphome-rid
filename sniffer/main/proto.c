// SPDX-License-Identifier: Apache-2.0
#include "proto.h"

#include <stdio.h>
#include <string.h>

uint16_t proto_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

int proto_frame(const char *json, char *out, size_t out_size)
{
    size_t n = strlen(json);
    if (n + 6 > out_size || n + 6 > PROTO_MAX_LINE) {  // '*' + 4 hex + '\n'
        return -1;
    }
    memcpy(out, json, n);
    snprintf(out + n, out_size - n, "*%04X\n", proto_crc16((const uint8_t *)json, n));
    return (int)(n + 6);
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool proto_parse_line(char *line, size_t len, const char **json_out)
{
    while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) {
        len--;
    }
    if (len < 7 || line[0] != '{' || line[len - 5] != '*') {
        return false;
    }
    uint16_t want = 0;
    for (size_t i = len - 4; i < len; i++) {
        int v = hexval(line[i]);
        if (v < 0) return false;
        want = (uint16_t)((want << 4) | v);
    }
    size_t jlen = len - 5;
    if (proto_crc16((const uint8_t *)line, jlen) != want) {
        return false;
    }
    line[jlen] = '\0';
    *json_out = line;
    return true;
}

#ifdef ESP_PLATFORM
#include <stdarg.h>
#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define PROTO_UART UART_NUM_0
#define PROTO_BAUD 115200

static SemaphoreHandle_t s_tx_lock;
static uint32_t s_seq;

void proto_init(void)
{
    const uart_config_t cfg = {
        .baud_rate = PROTO_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(PROTO_UART, 2048, 4096, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(PROTO_UART, &cfg));
    // Default UART0 pins (= ROM bootloader pins), so nothing to route.
    s_tx_lock = xSemaphoreCreateMutex();
    // Taking UART0 over from the ROM puts a glitch byte on TX. End that line
    // here so the first frame (`hello`) starts on a clean one.
    uart_write_bytes(PROTO_UART, "\n", 1);
}

void proto_send(const char *type, const char *fmt, ...)
{
    static char body[PROTO_MAX_LINE];
    static char json[PROTO_MAX_LINE];
    static char line[PROTO_MAX_LINE + 8];

    xSemaphoreTake(s_tx_lock, portMAX_DELAY);
    va_list ap;
    va_start(ap, fmt);
    int bl = vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);
    if (bl >= 0 && bl < (int)sizeof(body)) {
        int jl = snprintf(json, sizeof(json), "{\"t\":\"%s\",\"s\":%lu%s%s}", type,
                          (unsigned long)s_seq, bl ? "," : "", body);
        if (jl > 0 && jl < (int)sizeof(json)) {
            int n = proto_frame(json, line, sizeof(line));
            if (n > 0) {
                uart_write_bytes(PROTO_UART, line, n);
                s_seq++;
            }
        }
    }
    xSemaphoreGive(s_tx_lock);
}

const char *proto_recv(void)
{
    static char line[PROTO_MAX_LINE + 1];
    size_t n = 0;
    bool discard = false;  // inside an overlong line: skip to the next '\n'
    for (;;) {
        uint8_t c;
        if (uart_read_bytes(PROTO_UART, &c, 1, portMAX_DELAY) != 1) continue;
        if (c == '\n') {
            const char *json;
            line[n] = '\0';
            bool ok = !discard && proto_parse_line(line, n, &json);
            n = 0;
            discard = false;
            if (ok) return json;
        } else if (discard) {
            continue;
        } else if (n < PROTO_MAX_LINE) {
            line[n++] = (char)c;
        } else {
            n = 0;
            discard = true;
        }
    }
}
#endif
