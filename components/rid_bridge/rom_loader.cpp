// SPDX-License-Identifier: Apache-2.0
#include "rom_loader.h"

#include <cstring>

#include "esphome/core/log.h"

namespace esphome {
namespace rid_bridge {

static const char *const TAG = "rid_bridge.rom";

void RomLoader::assert_low_(InternalGPIOPin *pin) {
  pin->digital_write(false);
  pin->pin_mode(gpio::FLAG_OUTPUT);
}

// High impedance: the sniffer's own pull-ups take over, as with an open-drain output.
void RomLoader::release_(InternalGPIOPin *pin) { pin->pin_mode(gpio::FLAG_INPUT); }

void RomLoader::drain_() {
  uint8_t b;
  while (this->uart_->available() && this->uart_->read_byte(&b)) {
  }
  this->dec_.reset();
}

void RomLoader::send_(const std::vector<uint8_t> &frame) {
  this->uart_->write_array(frame.data(), frame.size());
  this->uart_->flush();
}

bool RomLoader::wait_response_(uint8_t cmd, uint32_t timeout_ms, rom::Response &resp) {
  std::vector<uint8_t> pkt;
  uint32_t start = millis();
  while (millis() - start < timeout_ms) {
    if (!this->uart_->available()) {
      delay(1);
      continue;
    }
    uint8_t b;
    if (!this->uart_->read_byte(&b))
      continue;
    if (this->dec_.feed(b, pkt) && rom::parse_response(pkt, resp) && resp.cmd == cmd)
      return true;
  }
  return false;
}

bool RomLoader::command_(uint8_t cmd, const std::vector<uint8_t> &data, uint32_t timeout_ms, rom::Response &resp,
                         uint32_t checksum) {
  this->send_(rom::request(cmd, data, checksum));
  if (!this->wait_response_(cmd, timeout_ms, resp)) {
    ESP_LOGW(TAG, "No answer to command 0x%02X", cmd);
    this->last_error_ = 0xFF;
    return false;
  }
  if (!resp.ok()) {
    this->last_error_ = resp.error();
    ESP_LOGW(TAG, "Command 0x%02X failed, error 0x%02X", cmd, this->last_error_);
    return false;
  }
  return true;
}

bool RomLoader::enter_by_pins() {
  if (!this->has_pins())
    return false;
  this->en_->setup();
  this->boot_->setup();
  assert_low_(this->boot_);
  assert_low_(this->en_);
  delay(100);
  release_(this->en_);  // strapping pins are sampled now: GPIO0 low = download mode
  delay(100);
  release_(this->boot_);
  return this->sync(10);
}

bool RomLoader::sync(int attempts) {
  delay(50);  // let the ROM print its banner, then throw it away
  this->drain_();
  auto sync = rom::request(rom::SYNC, rom::sync_payload());
  for (int attempt = 0; attempt < attempts; attempt++) {
    this->send_(sync);
    rom::Response r;
    if (this->wait_response_(rom::SYNC, 100, r)) {
      delay(50);  // the ROM answers SYNC several times
      this->drain_();
      ESP_LOGI(TAG, "ROM loader synced (attempt %d)", attempt + 1);
      return true;
    }
  }
  ESP_LOGW(TAG, "ROM loader did not answer SYNC");
  return false;
}

bool RomLoader::read_chip_id(uint32_t &chip_id) {
  rom::Response r;
  if (!this->command_(rom::GET_SECURITY_INFO, {}, 500, r))
    return false;
  if (r.payload_len() < 20)
    return false;  // old ROM without chip_id
  chip_id = r.data[12] | (r.data[13] << 8) | (r.data[14] << 16) | (static_cast<uint32_t>(r.data[15]) << 24);
  return true;
}

bool RomLoader::change_baud(uint32_t baud) {
  rom::Response r;
  if (!this->command_(rom::CHANGE_BAUDRATE, rom::change_baud_payload(baud), 500, r))
    return false;
  this->uart_->set_baud_rate(baud);
  this->uart_->load_settings(false);
  delay(50);
  this->drain_();
  return true;
}

bool RomLoader::spi_attach() {
  rom::Response r;
  if (!this->command_(rom::SPI_ATTACH, rom::spi_attach_payload(), 1000, r))
    return false;
  // 4 MB is enough to address any sniffer image; the real chip may be larger.
  return this->command_(rom::SPI_SET_PARAMS, rom::spi_set_params_payload(4 * 1024 * 1024), 1000, r);
}

bool RomLoader::flash_begin(uint32_t size, uint32_t offset) {
  rom::Response r;
  // Erase happens here: about 30 s per MB in the worst case.
  uint32_t timeout = 5000 + (size / 1024) * 40;
  return this->command_(rom::FLASH_BEGIN, rom::flash_begin_payload(size, offset, true), timeout, r);
}

bool RomLoader::flash_block(const uint8_t *data, size_t len, uint32_t seq) {
  uint32_t cks = 0;
  auto payload = rom::flash_data_payload(data, len, seq, cks);
  for (int attempt = 0; attempt < 3; attempt++) {
    rom::Response r;
    if (this->command_(rom::FLASH_DATA, payload, 3000, r, cks))
      return true;
    this->drain_();
  }
  return false;
}

bool RomLoader::flash_md5(uint32_t offset, uint32_t size, char *hex) {
  rom::Response r;
  uint32_t timeout = 3000 + (size / 1024) * 10;
  if (!this->command_(rom::SPI_FLASH_MD5, rom::flash_md5_payload(offset, size), timeout, r))
    return false;
  if (r.data.size() < 32)
    return false;
  memcpy(hex, r.data.data(), 32);
  hex[32] = '\0';
  return true;
}

void RomLoader::reset_to_app(uint32_t run_baud, bool s3_soft) {
  rom::Response r;
  if (s3_soft) {
    if (!this->command_(rom::WRITE_REG,
                        rom::write_reg_payload(rom::S3_RTC_CNTL_OPTION1_REG, 0, rom::S3_RTC_CNTL_FORCE_DOWNLOAD_BOOT),
                        500, r))
      ESP_LOGE(TAG, "Could not clear FORCE_DOWNLOAD_BOOT; the sniffer may stay in the loader until power-cycled");
  }
  if (this->en_ != nullptr) {
    if (this->boot_ != nullptr)
      release_(this->boot_);
    this->en_->setup();
    assert_low_(this->en_);
    delay(100);
    release_(this->en_);
  } else if (s3_soft) {
    // System reset through the RTC controller; the ROM does not answer this one.
    this->send_(rom::request(rom::WRITE_REG, rom::write_reg_payload(rom::S3_RTC_CNTL_OPTIONS0_REG,
                                                                     rom::S3_RTC_CNTL_SW_SYS_RST,
                                                                     rom::S3_RTC_CNTL_SW_SYS_RST)));
    delay(20);
  } else {
    ESP_LOGW(TAG, "No EN wire: the sniffer stays in the ROM loader until it is power-cycled");
  }
  this->uart_->set_baud_rate(run_baud);
  this->uart_->load_settings(false);
  delay(10);
  this->drain_();
}

}  // namespace rid_bridge
}  // namespace esphome
