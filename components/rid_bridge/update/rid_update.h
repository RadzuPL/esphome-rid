// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <atomic>
#include <string>

#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/components/http_request/http_request.h"
#include "esphome/components/update/update_entity.h"

#include "../rid_bridge.h"

namespace esphome {
namespace rid_bridge {

// Home Assistant update entity for the sniffer firmware. Reads manifest.json
// from the GitHub release, picks the image for the sniffer's chip and board,
// checks it against the manifest SHA-256 (first download), then flashes it
// through the ROM loader (second download) and verifies the flash MD5.
class RidSnifferUpdate : public update::UpdateEntity, public PollingComponent, public Parented<RidBridge> {
 public:
  void setup() override;
  void update() override;  // PollingComponent: check for a new release
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

  void perform(bool force) override;
  void check() override { this->update(); }

  void set_http(http_request::HttpRequestComponent *http) { this->http_ = http; }
  void set_en_pin(InternalGPIOPin *pin) { this->en_ = pin; }
  void set_boot_pin(InternalGPIOPin *pin) { this->boot_ = pin; }
  void set_source(const std::string &url) { this->source_ = url; }
  void set_flash_baud_rate(uint32_t baud) { this->flash_baud_ = baud; }
  void set_fallback_target(const std::string &chip, const std::string &board) {
    this->fallback_chip_ = chip;
    this->fallback_board_ = board;
  }

 protected:
  struct Build {
    std::string version;
    std::string url;
    std::string sha256;
    uint32_t size{0};
  };

  static void check_task_(void *arg);
  static void flash_task_(void *arg);
  bool fetch_manifest_(Build &out, std::string &err);
  bool download_(const std::string &url, uint32_t size, class RomLoader *loader, char *sha_hex, char *md5_hex,
                 float p_from, float p_to);
  void target_(std::string &chip, std::string &board) const;
  void set_progress_(float p);
  void refresh_state_();
  void schedule_retry_(uint32_t ms);
  void finish_(const char *error);

  http_request::HttpRequestComponent *http_{nullptr};
  InternalGPIOPin *en_{nullptr};
  InternalGPIOPin *boot_{nullptr};
  std::string source_;
  uint32_t flash_baud_{460800};
  std::string fallback_chip_;
  std::string fallback_board_{"generic"};

  Build build_;  // last manifest match; written on the main loop only
  uint32_t retry_ms_{0};  // current back-off after a failed check, 0 = none
  std::atomic<bool> busy_{false};
};

}  // namespace rid_bridge
}  // namespace esphome
