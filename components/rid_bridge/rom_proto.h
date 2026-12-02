// SPDX-License-Identifier: Apache-2.0
#pragma once
// Pure helpers for the ESP ROM serial bootloader protocol (the one esptool
// speaks): SLIP framing, request packing, response parsing. No I/O here, so
// the same code is unit-tested on the host (tests/bridge).
//
// Reference: https://docs.espressif.com/projects/esptool/en/latest/esp32/advanced-topics/serial-protocol.html

#include <cstddef>
#include <cstdint>
#include <vector>

namespace esphome {
namespace rid_bridge {
namespace rom {

enum Cmd : uint8_t {
  FLASH_BEGIN = 0x02,
  FLASH_DATA = 0x03,
  FLASH_END = 0x04,
  SYNC = 0x08,
  WRITE_REG = 0x09,
  READ_REG = 0x0A,
  SPI_SET_PARAMS = 0x0B,
  SPI_ATTACH = 0x0D,
  CHANGE_BAUDRATE = 0x0F,
  SPI_FLASH_MD5 = 0x13,
  GET_SECURITY_INFO = 0x14,
};

static const uint8_t SLIP_END = 0xC0;
static const uint8_t SLIP_ESC = 0xDB;
static const uint8_t SLIP_ESC_END = 0xDC;
static const uint8_t SLIP_ESC_ESC = 0xDD;

static const uint32_t FLASH_BLOCK = 0x400;  // ROM loader write block size
static const uint8_t CHECKSUM_SEED = 0xEF;

// Chip IDs reported by GET_SECURITY_INFO (ESP32-S2 and later ROMs).
static const uint32_t CHIP_ID_ESP32S3 = 9;
static const uint32_t CHIP_ID_ESP32C6 = 13;

// ESP32-S3 RTC registers used to enter/leave download mode without EN/BOOT
// wires (same addresses esptool uses).
static const uint32_t S3_RTC_CNTL_OPTIONS0_REG = 0x60008000;  // bit 31: SW_SYS_RST
static const uint32_t S3_RTC_CNTL_SW_SYS_RST = 1u << 31;
static const uint32_t S3_RTC_CNTL_OPTION1_REG = 0x6000812C;  // bit 0: FORCE_DOWNLOAD_BOOT
static const uint32_t S3_RTC_CNTL_FORCE_DOWNLOAD_BOOT = 1u << 0;

uint8_t checksum(const uint8_t *data, size_t len);

// Appends `in` SLIP-encoded (with both END delimiters) to `out`.
void slip_encode(const uint8_t *in, size_t len, std::vector<uint8_t> &out);

// Builds a full SLIP-framed request. `checksum_value` only matters for
// FLASH_DATA (the ROM ignores it for other commands).
std::vector<uint8_t> request(uint8_t cmd, const std::vector<uint8_t> &data, uint32_t checksum_value = 0);

void put_u32(std::vector<uint8_t> &v, uint32_t x);

std::vector<uint8_t> sync_payload();
std::vector<uint8_t> spi_attach_payload();
std::vector<uint8_t> spi_set_params_payload(uint32_t flash_size);
// `encrypted_field` adds the 5th word ESP32-S2 and later ROMs expect.
std::vector<uint8_t> flash_begin_payload(uint32_t size, uint32_t offset, bool encrypted_field);
// Block is padded with 0xFF to FLASH_BLOCK; returns the payload and sets `cks`.
std::vector<uint8_t> flash_data_payload(const uint8_t *block, size_t len, uint32_t seq, uint32_t &cks);
std::vector<uint8_t> flash_md5_payload(uint32_t offset, uint32_t size);
std::vector<uint8_t> change_baud_payload(uint32_t new_baud);
// WRITE_REG: *addr = (*addr & ~mask) | (value & mask), then waits delay_us.
std::vector<uint8_t> write_reg_payload(uint32_t addr, uint32_t value, uint32_t mask, uint32_t delay_us = 0);

// Incremental SLIP decoder: feed bytes, get complete packets.
class SlipDecoder {
 public:
  // Returns true when `pkt` holds a complete decoded packet.
  bool feed(uint8_t b, std::vector<uint8_t> &pkt);
  void reset() {
    this->buf_.clear();
    this->in_ = false;
    this->esc_ = false;
  }

 protected:
  std::vector<uint8_t> buf_;
  bool in_{false};
  bool esc_{false};
};

struct Response {
  uint8_t cmd{0};
  uint32_t value{0};
  std::vector<uint8_t> data;  // payload followed by the status bytes
  // The ROMs differ in how many status bytes they append (2 or 4), so the
  // status is located by the payload length of each command instead.
  size_t payload_len() const;
  bool ok() const;  // status byte == 0
  uint8_t error() const;
};

// Parses a decoded packet; false if it is not a response.
bool parse_response(const std::vector<uint8_t> &pkt, Response &r);

}  // namespace rom
}  // namespace rid_bridge
}  // namespace esphome
