// SPDX-License-Identifier: Apache-2.0
// Host-side tests for the line protocol: cc -I../main test_proto.c ../main/proto.c
#include "proto.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    assert(proto_crc16((const uint8_t *)"123456789", 9) == 0x29B1);

    char line[600];
    int n = proto_frame("{\"t\":\"ping\",\"s\":1}", line, sizeof(line));
    assert(n == (int)strlen(line));
    printf("framed: %s", line);

    const char *json = NULL;
    char copy[600];
    strcpy(copy, line);
    assert(proto_parse_line(copy, strlen(copy), &json));
    assert(strcmp(json, "{\"t\":\"ping\",\"s\":1}") == 0);

    strcpy(copy, line);
    copy[3] ^= 1;  // corrupt payload
    assert(!proto_parse_line(copy, strlen(copy), &json));

    strcpy(copy, "ESP-ROM:esp32s3-20210327\r\n");  // boot log must be ignored
    assert(!proto_parse_line(copy, strlen(copy), &json));

    char big[700];
    memset(big, 'a', sizeof(big) - 1);
    big[sizeof(big) - 1] = 0;
    assert(proto_frame(big, line, sizeof(line)) == -1);

    puts("proto: all tests passed");
    return 0;
}
