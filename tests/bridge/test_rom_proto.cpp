// SPDX-License-Identifier: Apache-2.0
// Host tests for components/rid_bridge/rom_proto.*:
//   g++ -std=c++17 -Wall -Wextra -I../../components/rid_bridge
//       test_rom_proto.cpp ../../components/rid_bridge/rom_proto.cpp -o t
//   ./t
#include "rom_proto.h"

#include <cstdio>
#include <cstdlib>

using namespace esphome::rid_bridge::rom;

static int failures = 0;
#define CHECK(c)                                                  \
  do {                                                            \
    if (!(c)) {                                                   \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);    \
      failures++;                                                 \
    }                                                             \
  } while (0)

static void test_sync_request() {
  // Same bytes esptool sends for SYNC.
  auto r = request(SYNC, sync_payload());
  CHECK(r.size() == 46);
  const uint8_t head[] = {0xC0, 0x00, 0x08, 0x24, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07, 0x07, 0x12, 0x20};
  for (size_t i = 0; i < sizeof(head); i++)
    CHECK(r[i] == head[i]);
  for (size_t i = sizeof(head); i < r.size() - 1; i++)
    CHECK(r[i] == 0x55);
  CHECK(r.back() == 0xC0);
}

static void test_slip_escapes_roundtrip() {
  const uint8_t in[] = {0x01, 0xC0, 0x02, 0xDB, 0x03};
  std::vector<uint8_t> enc;
  slip_encode(in, sizeof(in), enc);
  const uint8_t want[] = {0xC0, 0x01, 0xDB, 0xDC, 0x02, 0xDB, 0xDD, 0x03, 0xC0};
  CHECK(enc.size() == sizeof(want));
  for (size_t i = 0; i < sizeof(want) && i < enc.size(); i++)
    CHECK(enc[i] == want[i]);

  SlipDecoder dec;
  std::vector<uint8_t> pkt;
  int got = 0;
  // Leading noise (boot log) must be ignored.
  for (uint8_t b : {uint8_t('e'), uint8_t('t'), uint8_t('\n')})
    got += dec.feed(b, pkt);
  for (uint8_t b : enc)
    got += dec.feed(b, pkt);
  CHECK(got == 1);
  CHECK(pkt.size() == sizeof(in));
  for (size_t i = 0; i < sizeof(in) && i < pkt.size(); i++)
    CHECK(pkt[i] == in[i]);
}

static void test_back_to_back_packets() {
  // ROM answers SYNC several times; packets share END delimiters.
  const uint8_t stream[] = {0xC0, 0x01, 0x08, 0x02, 0x00, 0, 0, 0, 0, 0x00, 0x00, 0xC0,
                            0xC0, 0x01, 0x08, 0x02, 0x00, 0, 0, 0, 0, 0x00, 0x00, 0xC0};
  SlipDecoder dec;
  std::vector<uint8_t> pkt;
  int got = 0;
  for (uint8_t b : stream) {
    if (dec.feed(b, pkt)) {
      got++;
      Response r;
      CHECK(parse_response(pkt, r));
      CHECK(r.cmd == SYNC);
      CHECK(r.ok());
    }
  }
  CHECK(got == 2);
}

static void test_checksum_and_flash_data() {
  const uint8_t one[] = {0x12};
  CHECK(checksum(one, 1) == (0xEF ^ 0x12));
  uint8_t block[10];
  for (int i = 0; i < 10; i++)
    block[i] = static_cast<uint8_t>(i);
  uint32_t cks = 0;
  auto d = flash_data_payload(block, sizeof(block), 7, cks);
  CHECK(d.size() == 16 + FLASH_BLOCK);
  CHECK(d[0] == 0x00 && d[1] == 0x04);  // block size 0x400
  CHECK(d[4] == 7);                     // seq
  CHECK(d[16 + 9] == 9 && d[16 + 10] == 0xFF && d.back() == 0xFF);
  uint8_t want = 0xEF;
  for (int i = 0; i < 10; i++)
    want ^= static_cast<uint8_t>(i);
  for (uint32_t i = 10; i < FLASH_BLOCK; i++)
    want ^= 0xFF;
  CHECK(cks == want);
}

static void test_flash_begin() {
  auto d = flash_begin_payload(0x400 * 3 + 1, 0, true);
  CHECK(d.size() == 20);
  CHECK(d[4] == 4);  // 4 blocks
  CHECK(flash_begin_payload(10, 0, false).size() == 16);
}

static void test_write_reg() {
  auto d = write_reg_payload(S3_RTC_CNTL_OPTION1_REG, 0, S3_RTC_CNTL_FORCE_DOWNLOAD_BOOT);
  CHECK(d.size() == 16);
  CHECK(d[0] == 0x2C && d[1] == 0x81 && d[2] == 0x00 && d[3] == 0x60);  // little endian address
  CHECK(d[8] == 1 && d[12] == 0);                                        // mask, delay
}

static Response resp(uint8_t cmd, std::vector<uint8_t> data) {
  std::vector<uint8_t> pkt = {0x01, cmd, uint8_t(data.size()), uint8_t(data.size() >> 8), 0, 0, 0, 0};
  pkt.insert(pkt.end(), data.begin(), data.end());
  Response r;
  CHECK(parse_response(pkt, r));
  return r;
}

static void test_status_location() {
  CHECK(resp(FLASH_BEGIN, {0, 0}).ok());
  CHECK(resp(FLASH_BEGIN, {0, 0, 0, 0}).ok());
  Response bad = resp(FLASH_DATA, {1, 0x07, 0, 0});
  CHECK(!bad.ok() && bad.error() == 0x07);

  std::vector<uint8_t> md5(32, 'a');
  md5.push_back(0);
  md5.push_back(0);
  CHECK(resp(SPI_FLASH_MD5, md5).ok());
  md5[32] = 1;
  CHECK(!resp(SPI_FLASH_MD5, md5).ok());

  std::vector<uint8_t> sec(20, 0);
  sec[12] = 9;  // chip_id = ESP32-S3
  sec.insert(sec.end(), {0, 0, 0, 0});
  Response s = resp(GET_SECURITY_INFO, sec);
  CHECK(s.payload_len() == 20 && s.ok());
  CHECK(resp(GET_SECURITY_INFO, std::vector<uint8_t>(14, 0)).payload_len() == 12);

  Response r;
  CHECK(!parse_response({0x00, 0x08, 0, 0, 0, 0, 0, 0}, r));  // a request, not a response
  CHECK(!parse_response({0x01, 0x08, 9, 0, 0, 0, 0, 0, 0}, r));  // truncated
}

int main() {
  test_sync_request();
  test_slip_escapes_roundtrip();
  test_back_to_back_packets();
  test_checksum_and_flash_data();
  test_flash_begin();
  test_status_location();
  test_write_reg();
  CHECK(resp(WRITE_REG, {0, 0}).ok());
  if (failures) {
    std::printf("%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("rom_proto: all tests passed\n");
  return 0;
}
