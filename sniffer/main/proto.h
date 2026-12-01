// SPDX-License-Identifier: Apache-2.0
// Line protocol to the ESPHome bridge. See docs/protocol.md.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#define PROTO_VERSION 1
#define PROTO_MAX_LINE 768

// CRC-16/CCITT-FALSE. Check: "123456789" -> 0x29B1.
uint16_t proto_crc16(const uint8_t *data, size_t len);

// Frames `json` as "<json>*XXXX\n" into `out`. Returns length or -1 if it does not fit.
int proto_frame(const char *json, char *out, size_t out_size);

// Validates a received line (without '\n'). On success writes the JSON part
// (NUL terminated, in place) and returns true.
bool proto_parse_line(char *line, size_t len, const char **json_out);

#ifdef ESP_PLATFORM
// UART0 transport.
void proto_init(void);
// printf-style: body of the JSON object without braces, "t" and "s".
// Example: proto_send("hello", "\"proto\":%d", PROTO_VERSION);
void proto_send(const char *type, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
// Blocks until a valid frame arrives; returns its JSON (static buffer).
const char *proto_recv(void);
#endif
