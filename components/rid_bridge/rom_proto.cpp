// SPDX-License-Identifier: Apache-2.0
#include "rom_proto.h"

namespace esphome {
namespace rid_bridge {
namespace rom {

uint8_t checksum(const uint8_t *data, size_t len) {
  uint8_t c = CHECKSUM_SEED;
  for (size_t i = 0; i < len; i++)
    c ^= data[i];
  return c;
}

void slip_encode(const uint8_t *in, size_t len, std::vector<uint8_t> &out) {
  out.push_back(SLIP_END);
  for (size_t i = 0; i < len; i++) {
    if (in[i] == SLIP_END) {
      out.push_back(SLIP_ESC);
      out.push_back(SLIP_ESC_END);
    } else if (in[i] == SLIP_ESC) {
      out.push_back(SLIP_ESC);
      out.push_back(SLIP_ESC_ESC);
    } else {
      out.push_back(in[i]);
    }
  }
  out.push_back(SLIP_END);
}

void put_u32(std::vector<uint8_t> &v, uint32_t x) {
  for (int i = 0; i < 4; i++)
    v.push_back(static_cast<uint8_t>(x >> (8 * i)));
}

std::vector<uint8_t> request(uint8_t cmd, const std::vector<uint8_t> &data, uint32_t checksum_value) {
  std::vector<uint8_t> raw;
  raw.reserve(8 + data.size());
  raw.push_back(0x00);  // direction: request
  raw.push_back(cmd);
  raw.push_back(static_cast<uint8_t>(data.size()));
  raw.push_back(static_cast<uint8_t>(data.size() >> 8));
  put_u32(raw, checksum_value);
  raw.insert(raw.end(), data.begin(), data.end());
  std::vector<uint8_t> out;
  out.reserve(raw.size() + raw.size() / 16 + 2);
  slip_encode(raw.data(), raw.size(), out);
  return out;
}

std::vector<uint8_t> sync_payload() {
  std::vector<uint8_t> d = {0x07, 0x07, 0x12, 0x20};
  d.insert(d.end(), 32, 0x55);
  return d;
}

std::vector<uint8_t> spi_attach_payload() { return std::vector<uint8_t>(8, 0); }

std::vector<uint8_t> spi_set_params_payload(uint32_t flash_size) {
  std::vector<uint8_t> d;
  put_u32(d, 0);           // flash id
  put_u32(d, flash_size);  // total size
  put_u32(d, 64 * 1024);   // block size
  put_u32(d, 4 * 1024);    // sector size
  put_u32(d, 256);         // page size
  put_u32(d, 0xFFFF);      // status mask
  return d;
}

std::vector<uint8_t> flash_begin_payload(uint32_t size, uint32_t offset, bool encrypted_field) {
  uint32_t blocks = (size + FLASH_BLOCK - 1) / FLASH_BLOCK;
  std::vector<uint8_t> d;
  put_u32(d, size);  // erase size
  put_u32(d, blocks);
  put_u32(d, FLASH_BLOCK);
  put_u32(d, offset);
  if (encrypted_field)
    put_u32(d, 0);  // not encrypted
  return d;
}

std::vector<uint8_t> flash_data_payload(const uint8_t *block, size_t len, uint32_t seq, uint32_t &cks) {
  std::vector<uint8_t> d;
  d.reserve(16 + FLASH_BLOCK);
  put_u32(d, FLASH_BLOCK);
  put_u32(d, seq);
  put_u32(d, 0);
  put_u32(d, 0);
  d.insert(d.end(), block, block + len);
  if (len < FLASH_BLOCK)
    d.insert(d.end(), FLASH_BLOCK - len, 0xFF);
  cks = checksum(d.data() + 16, FLASH_BLOCK);
  return d;
}

std::vector<uint8_t> write_reg_payload(uint32_t addr, uint32_t value, uint32_t mask, uint32_t delay_us) {
  std::vector<uint8_t> d;
  put_u32(d, addr);
  put_u32(d, value);
  put_u32(d, mask);
  put_u32(d, delay_us);
  return d;
}

std::vector<uint8_t> flash_md5_payload(uint32_t offset, uint32_t size) {
  std::vector<uint8_t> d;
  put_u32(d, offset);
  put_u32(d, size);
  put_u32(d, 0);
  put_u32(d, 0);
  return d;
}

std::vector<uint8_t> change_baud_payload(uint32_t new_baud) {
  std::vector<uint8_t> d;
  put_u32(d, new_baud);
  put_u32(d, 0);  // 0 = talking to the ROM, not the stub
  return d;
}

bool SlipDecoder::feed(uint8_t b, std::vector<uint8_t> &pkt) {
  if (b == SLIP_END) {
    if (this->in_ && !this->buf_.empty()) {
      pkt.swap(this->buf_);
      this->buf_.clear();
      this->esc_ = false;
      // Stay "in": the END that closes a packet may also open the next one.
      return true;
    }
    this->in_ = true;
    this->buf_.clear();
    this->esc_ = false;
    return false;
  }
  if (!this->in_)
    return false;  // noise between packets (e.g. boot log)
  if (this->esc_) {
    this->esc_ = false;
    if (b == SLIP_ESC_END) {
      this->buf_.push_back(SLIP_END);
    } else if (b == SLIP_ESC_ESC) {
      this->buf_.push_back(SLIP_ESC);
    } else {  // invalid escape: drop the packet
      this->in_ = false;
      this->buf_.clear();
    }
    return false;
  }
  if (b == SLIP_ESC) {
    this->esc_ = true;
    return false;
  }
  if (this->buf_.size() < 4096)
    this->buf_.push_back(b);
  return false;
}

size_t Response::payload_len() const {
  if (this->cmd == SPI_FLASH_MD5)
    return 32;  // ROM answers with the digest as 32 hex characters
  if (this->cmd == GET_SECURITY_INFO)
    return this->data.size() >= 22 ? 20 : 12;  // with or without chip_id/api_version
  return 0;
}

bool Response::ok() const {
  size_t i = this->payload_len();
  return this->data.size() >= i + 2 && this->data[i] == 0;
}

uint8_t Response::error() const {
  size_t i = this->payload_len();
  return this->data.size() >= i + 2 ? this->data[i + 1] : 0xFF;
}

bool parse_response(const std::vector<uint8_t> &pkt, Response &r) {
  if (pkt.size() < 8 || pkt[0] != 0x01)
    return false;
  uint16_t size = static_cast<uint16_t>(pkt[2] | (pkt[3] << 8));
  if (pkt.size() < 8u + size)
    return false;
  r.cmd = pkt[1];
  r.value = static_cast<uint32_t>(pkt[4]) | (static_cast<uint32_t>(pkt[5]) << 8) |
            (static_cast<uint32_t>(pkt[6]) << 16) | (static_cast<uint32_t>(pkt[7]) << 24);
  r.data.assign(pkt.begin() + 8, pkt.begin() + 8 + size);
  return true;
}

}  // namespace rom
}  // namespace rid_bridge
}  // namespace esphome
