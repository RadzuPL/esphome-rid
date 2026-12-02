// SPDX-License-Identifier: Apache-2.0
#pragma once
// Talks to the sniffer's ROM serial bootloader over the bridge UART.
// Blocking calls with timeouts: run it from a worker task, never from loop().

#include <cstdint>
#include <vector>

#include "esphome/core/hal.h"
#include "esphome/components/uart/uart_component.h"

#include "rom_proto.h"

namespace esphome {
namespace rid_bridge {

class RomLoader {
 public:
  RomLoader(uart::UARTComponent *uart, InternalGPIOPin *en, InternalGPIOPin *boot)
      : uart_(uart), en_(en), boot_(boot) {}

  // True when both EN and BOOT are wired.
  bool has_pins() const { return this->en_ != nullptr && this->boot_ != nullptr; }
  // Reset into the ROM loader with the wires (BOOT low while EN is released) and SYNC.
  bool enter_by_pins();
  // SYNC with a ROM loader that is already running (e.g. the sniffer rebooted
  // itself into download mode). Throws away whatever came before.
  bool sync(int attempts);
  // Reads the chip ID; false if the ROM does not support GET_SECURITY_INFO.
  bool read_chip_id(uint32_t &chip_id);
  // Switches ROM and our UART to `baud`.
  bool change_baud(uint32_t baud);
  bool spi_attach();
  bool flash_begin(uint32_t size, uint32_t offset);
  bool flash_block(const uint8_t *data, size_t len, uint32_t seq);
  // Fills `hex` (33 bytes) with the ROM's MD5 of the flash region.
  bool flash_md5(uint32_t offset, uint32_t size, char *hex);
  // Leaves the ROM loader and restores `run_baud` on our UART. `s3_soft` means
  // the sniffer entered download mode by itself (ESP32-S3 FORCE_DOWNLOAD_BOOT):
  // that flag is cleared first, otherwise every reset would land in the loader.
  // Pulses EN when wired, else resets the S3 through its RTC register.
  void reset_to_app(uint32_t run_baud, bool s3_soft);

  uint8_t last_error() const { return this->last_error_; }

 protected:
  static void assert_low_(InternalGPIOPin *pin);
  static void release_(InternalGPIOPin *pin);
  void drain_();
  void send_(const std::vector<uint8_t> &frame);
  bool command_(uint8_t cmd, const std::vector<uint8_t> &data, uint32_t timeout_ms, rom::Response &resp,
                uint32_t checksum = 0);
  bool wait_response_(uint8_t cmd, uint32_t timeout_ms, rom::Response &resp);

  uart::UARTComponent *uart_;
  InternalGPIOPin *en_;
  InternalGPIOPin *boot_;
  rom::SlipDecoder dec_;
  uint8_t last_error_{0};
};

}  // namespace rid_bridge
}  // namespace esphome
