// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <atomic>
#include <string>
#include <vector>

#include "esphome/core/automation.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/components/uart/uart.h"

namespace esphome {
namespace rid_bridge {

// CRC-16/CCITT-FALSE, same as sniffer/main/proto.c.
uint16_t crc16_ccitt_false(const uint8_t *data, size_t len);
// Validates "<json>*XXXX" (no newline). On success stores the JSON part in `json`.
bool parse_frame(const std::string &line, std::string &json);

class RidBridge : public Component, public uart::UARTDevice {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_drone_count_sensor(sensor::Sensor *s) { this->drone_count_ = s; }
  void set_version_text_sensor(text_sensor::TextSensor *s) { this->version_ = s; }
  void set_online_binary_sensor(binary_sensor::BinarySensor *s) { this->online_ = s; }
  void set_frames_bad_sensor(sensor::Sensor *s) { this->frames_bad_sensor_ = s; }

  void add_on_drone_callback(std::function<void(std::string)> &&cb) { this->drone_cb_.add(std::move(cb)); }
  void add_on_lost_callback(std::function<void(std::string)> &&cb) { this->lost_cb_.add(std::move(cb)); }

  // Sends a framed command, e.g. send_command("ping").
  void send_command(const std::string &type);

  // What the sniffer reported in its last `hello` or `stat` (empty until then).
  const std::string &sniffer_fw() const { return this->fw_; }
  const std::string &sniffer_chip() const { return this->chip_; }
  const std::string &sniffer_board() const { return this->board_; }
  void add_on_hello_callback(std::function<void()> &&cb) { this->hello_cb_.add(std::move(cb)); }

  // The sniffer updater takes the UART over while it flashes.
  void set_paused(bool paused) { this->paused_.store(paused); }
  bool is_paused() const { return this->paused_.load(); }
  uart::UARTComponent *get_uart() { return this->parent_; }
  static constexpr uint32_t ONLINE_TIMEOUT_MS = 30000;  // `stat` comes every 10 s
  bool is_sniffer_online() const {
    return this->last_rx_ms_ != 0 && millis() - this->last_rx_ms_ < ONLINE_TIMEOUT_MS;
  }

 protected:
  void handle_line_(const std::string &line);

  std::string buf_;
  bool discard_{false};
  uint32_t last_rx_ms_{0};
  uint32_t tx_seq_{0};
  uint32_t rx_seq_expected_{0};
  bool rx_seq_valid_{false};
  uint32_t frames_ok_{0};
  uint32_t frames_bad_{0};
  uint32_t frames_lost_{0};

  std::string fw_;
  std::string chip_;
  std::string board_;
  std::atomic<bool> paused_{false};
  uint32_t last_info_ms_{0};

  sensor::Sensor *drone_count_{nullptr};
  text_sensor::TextSensor *version_{nullptr};
  binary_sensor::BinarySensor *online_{nullptr};
  sensor::Sensor *frames_bad_sensor_{nullptr};

  CallbackManager<void(std::string)> drone_cb_;
  CallbackManager<void(std::string)> lost_cb_;
  CallbackManager<void()> hello_cb_;
};

class DroneTrigger : public Trigger<std::string> {
 public:
  explicit DroneTrigger(RidBridge *parent) {
    parent->add_on_drone_callback([this](const std::string &x) { this->trigger(x); });
  }
};

class LostTrigger : public Trigger<std::string> {
 public:
  explicit LostTrigger(RidBridge *parent) {
    parent->add_on_lost_callback([this](const std::string &x) { this->trigger(x); });
  }
};

}  // namespace rid_bridge
}  // namespace esphome
