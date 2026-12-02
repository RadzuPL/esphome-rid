// SPDX-License-Identifier: Apache-2.0
#include "rid_update.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>

#include "esphome/core/application.h"
#include "esphome/core/log.h"
#include "esphome/components/json/json_util.h"
#include "esphome/components/md5/md5.h"
#include "esphome/components/network/util.h"
#include "esphome/components/sha256/sha256.h"

#include "../rom_loader.h"

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace esphome {
namespace rid_bridge {

static const char *const TAG = "rid_bridge.update";
static const uint32_t RUN_BAUD = 115200;
static const uint32_t MAX_MANIFEST = 16 * 1024;
static const uint32_t MAX_IMAGE = 4 * 1024 * 1024;
static const uint32_t TASK_STACK = 10 * 1024;  // TLS handshake runs on this stack
// After a failed check: retry soon, then back off (the regular poll is hours).
static const uint32_t RETRY_FIRST_MS = 60 * 1000;
static const uint32_t RETRY_MAX_MS = 30 * 60 * 1000;

namespace {

struct CheckJob {
  RidSnifferUpdate *self;
  std::string chip, board, source;
  std::string version, url, sha256, error;
  uint32_t size{0};
};

struct FlashJob {
  RidSnifferUpdate *self;
  std::string chip, url, sha256;
  uint32_t size{0};
  const char *error{nullptr};
};

uint32_t chip_id_for(const std::string &chip) {
  if (chip == "esp32s3")
    return rom::CHIP_ID_ESP32S3;
  if (chip == "esp32c6")
    return rom::CHIP_ID_ESP32C6;
  return 0;
}

bool hex_equal(const char *a, const char *b) {
  for (; *a && *b; a++, b++)
    if (tolower(static_cast<unsigned char>(*a)) != tolower(static_cast<unsigned char>(*b)))
      return false;
  return *a == *b;
}

// https://github.com/<o>/<r>/releases/latest/download/manifest.json + 0.1.2 + file
//   -> https://github.com/<o>/<r>/releases/download/v0.1.2/<file>
// Pinning the tag keeps a release published mid-update from mixing files.
std::string asset_url(const std::string &source, const std::string &version, const std::string &file) {
  const std::string latest = "/releases/latest/download/";
  size_t p = source.find(latest);
  if (p != std::string::npos)
    return source.substr(0, p) + "/releases/download/v" + version + "/" + file;
  size_t slash = source.rfind('/');
  return (slash == std::string::npos ? std::string() : source.substr(0, slash + 1)) + file;
}

}  // namespace

void RidSnifferUpdate::setup() {
  this->update_info_.title = "esphome-rid sniffer";
  // Released (high impedance): the sniffer runs normally. Both wires are optional.
  for (InternalGPIOPin *pin : {this->en_, this->boot_}) {
    if (pin != nullptr) {
      pin->setup();
      pin->pin_mode(gpio::FLAG_INPUT);
    }
  }
  this->parent_->add_on_hello_callback([this]() {
    this->refresh_state_();
    // The manifest can only be matched once the sniffer's chip is known.
    if (this->build_.version.empty() && network::is_connected())
      this->update();
  });
  // First check once the network is up (the poll interval is hours).
  this->set_interval("first_check", 15000, [this]() {
    if (network::is_connected()) {
      this->cancel_interval("first_check");
      this->update();
    }
  });
}

void RidSnifferUpdate::dump_config() {
  ESP_LOGCONFIG(TAG, "RID sniffer updater");
  ESP_LOGCONFIG(TAG, "  Source: %s", this->source_.c_str());
  ESP_LOGCONFIG(TAG, "  Flash baud rate: %u", static_cast<unsigned>(this->flash_baud_));
  LOG_PIN("  EN pin: ", this->en_);
  LOG_PIN("  BOOT pin: ", this->boot_);
  if (this->en_ == nullptr || this->boot_ == nullptr)
    ESP_LOGCONFIG(TAG, "  EN and BOOT not both set: no reset by wire; ESP32-S3 sniffers enter the loader on command");
  if (!this->fallback_chip_.empty())
    ESP_LOGCONFIG(TAG, "  Fallback target: %s/%s", this->fallback_chip_.c_str(), this->fallback_board_.c_str());
}

void RidSnifferUpdate::target_(std::string &chip, std::string &board) const {
  chip = this->parent_->sniffer_chip();
  board = this->parent_->sniffer_board();
  if (chip.empty()) {
    chip = this->fallback_chip_;
    board = this->fallback_board_;
  }
  if (board.empty())
    board = "generic";
}

// Called on the main loop after a manifest check or a sniffer `hello`.
void RidSnifferUpdate::refresh_state_() {
  if (this->busy_.load())
    return;
  this->update_info_.current_version = this->parent_->sniffer_fw();
  if (this->build_.version.empty()) {
    // No manifest yet (or every check failed). Home Assistant reads an empty
    // latest version as "update available", so report the installed one.
    this->update_info_.latest_version = this->update_info_.current_version;
    this->state_ = update::UPDATE_STATE_NO_UPDATE;
  } else if (this->update_info_.current_version == this->build_.version) {
    this->state_ = update::UPDATE_STATE_NO_UPDATE;
  } else {
    // Also when the current version is unknown: that is how a silent sniffer gets reflashed.
    this->state_ = update::UPDATE_STATE_AVAILABLE;
  }
  this->publish_state();
}

void RidSnifferUpdate::update() {
  if (!network::is_connected() || this->busy_.exchange(true))
    return;
  this->cancel_timeout("retry_check");
  auto *job = new CheckJob();
  job->self = this;
  job->source = this->source_;
  this->target_(job->chip, job->board);
  if (xTaskCreate(&RidSnifferUpdate::check_task_, "rid_check", TASK_STACK, job, 1, nullptr) != pdPASS) {
    delete job;
    this->busy_.store(false);
  }
}

void RidSnifferUpdate::check_task_(void *arg) {
  auto *job = static_cast<CheckJob *>(arg);
  RidSnifferUpdate *self = job->self;

  std::string body;
  auto c = self->http_->get(job->source);
  if (c == nullptr) {
    // esp_http_client logs the reason just above (e.g. "Out of buffer").
    job->error = "manifest download failed (no connection, TLS or http_request buffer_size_tx too small)";
  } else if (c->status_code != 200) {
    job->error = "manifest download failed: HTTP " + std::to_string(c->status_code);
  } else {
    uint8_t buf[256];
    uint32_t last = millis();
    while (body.size() < MAX_MANIFEST) {
      int n = c->read(buf, sizeof(buf));
      auto r = http_request::http_read_loop_result(n, last, self->http_->get_timeout(), c->is_read_complete());
      if (r == http_request::HttpReadLoopResult::RETRY)
        continue;
      if (r != http_request::HttpReadLoopResult::DATA)
        break;
      body.append(reinterpret_cast<char *>(buf), n);
    }
    if (!c->is_read_complete())
      job->error = "manifest download incomplete";
  }
  if (c != nullptr)
    c->end();
  c.reset();

  if (job->error.empty()) {
    bool found = json::parse_json(body, [job](JsonObject root) -> bool {
      const char *version = root["version"] | "";
      if (*version == '\0' || !root["builds"].is<JsonArray>())
        return false;
      job->version = version;
      for (JsonObject b : root["builds"].as<JsonArray>()) {
        if (job->chip != (b["chip"] | "") || job->board != (b["board"] | "generic"))
          continue;
        job->url = asset_url(job->source, job->version, b["file"] | "");
        job->sha256 = b["sha256"] | "";
        job->size = b["size"] | 0u;
        return !job->sha256.empty() && job->size > 0 && job->size <= MAX_IMAGE;
      }
      return false;
    });
    if (!found)
      job->error = job->chip.empty() ? "sniffer chip unknown (no hello yet)"
                                     : "no image for " + job->chip + "/" + job->board + " in the manifest";
  }

  self->defer([job]() {
    RidSnifferUpdate *self = job->self;
    self->busy_.store(false);
    if (!job->error.empty()) {
      uint32_t retry = self->retry_ms_ == 0 ? RETRY_FIRST_MS : std::min(self->retry_ms_ * 2, RETRY_MAX_MS);
      self->retry_ms_ = retry;
      ESP_LOGW(TAG, "Check failed: %s; retrying in %u s", job->error.c_str(), static_cast<unsigned>(retry / 1000));
      self->status_set_warning();
      self->update_info_.summary = "Release check failed: " + job->error;
      self->schedule_retry_(retry);
    } else {
      self->retry_ms_ = 0;
      self->status_clear_warning();
      if (self->update_info_.summary.rfind("Release check failed", 0) == 0)
        self->update_info_.summary.clear();
      self->build_ = {job->version, job->url, job->sha256, job->size};
      self->update_info_.latest_version = job->version;
      self->update_info_.firmware_url = job->url;
      size_t p = job->source.find("/releases/");
      self->update_info_.release_url =
          p == std::string::npos ? std::string() : job->source.substr(0, p) + "/releases/tag/v" + job->version;
      ESP_LOGI(TAG, "Latest sniffer firmware %s for %s/%s", job->version.c_str(), job->chip.c_str(),
               job->board.c_str());
    }
    self->refresh_state_();
    delete job;
  });
  vTaskDelete(nullptr);
}

// Retries a failed check; while the network is down it waits another round
// instead of dropping the retry.
void RidSnifferUpdate::schedule_retry_(uint32_t ms) {
  this->set_timeout("retry_check", ms, [this, ms]() {
    if (network::is_connected()) {
      this->update();
    } else {
      this->schedule_retry_(ms);
    }
  });
}

void RidSnifferUpdate::perform(bool force) {
  if (this->build_.url.empty()) {
    ESP_LOGW(TAG, "No release known yet (the last check failed, see above); checking now");
    this->update();
    return;
  }
  if (this->state_ != update::UPDATE_STATE_AVAILABLE && !force)
    return;
  if (this->busy_.exchange(true)) {
    ESP_LOGW(TAG, "Busy");
    return;
  }
  auto *job = new FlashJob();
  job->self = this;
  std::string board;
  this->target_(job->chip, board);
  job->url = this->build_.url;
  job->sha256 = this->build_.sha256;
  job->size = this->build_.size;

  this->state_ = update::UPDATE_STATE_INSTALLING;
  this->update_info_.has_progress = true;
  this->update_info_.progress = 0;
  this->publish_state();

  if (xTaskCreate(&RidSnifferUpdate::flash_task_, "rid_flash", TASK_STACK, job, 1, nullptr) != pdPASS) {
    delete job;
    this->finish_("could not start the update task");
  }
}

void RidSnifferUpdate::set_progress_(float p) {
  this->defer("rid_progress", [this, p]() {
    this->update_info_.progress = p;
    this->publish_state();
  });
}

// Streams `url` once. Without `loader` it only hashes; with it every 1 KB
// block also goes to the sniffer's flash. Hashes are written as hex.
bool RidSnifferUpdate::download_(const std::string &url, uint32_t size, RomLoader *loader, char *sha_hex,
                                 char *md5_hex, float p_from, float p_to) {
  auto c = this->http_->get(url);
  if (c == nullptr || c->status_code != 200) {
    ESP_LOGE(TAG, "GET %s failed (%d)", url.c_str(), c == nullptr ? -1 : c->status_code);
    if (c != nullptr)
      c->end();
    return false;
  }
  sha256::SHA256 sha;
  md5::MD5Digest md5;
  sha.init();
  md5.init();
  uint8_t block[rom::FLASH_BLOCK];
  size_t fill = 0;
  uint32_t total = 0, seq = 0, last = millis();
  bool ok = true;
  int last_pct = -1;
  while (total < size) {
    int n = c->read(block + fill, std::min<size_t>(sizeof(block) - fill, size - total));
    auto r = http_request::http_read_loop_result(n, last, this->http_->get_timeout(), c->is_read_complete());
    if (r == http_request::HttpReadLoopResult::RETRY)
      continue;
    if (r != http_request::HttpReadLoopResult::DATA)
      break;
    sha.add(block + fill, n);
    md5.add(block + fill, n);
    fill += n;
    total += n;
    if (fill == sizeof(block) || total == size) {
      if (loader != nullptr && !loader->flash_block(block, fill, seq++)) {
        ESP_LOGE(TAG, "Writing block %u failed", static_cast<unsigned>(seq - 1));
        ok = false;
        break;
      }
      fill = 0;
    }
    int pct = static_cast<int>(100.0f * total / size);
    if (pct != last_pct) {
      last_pct = pct;
      this->set_progress_(p_from + (p_to - p_from) * total / size);
    }
  }
  c->end();
  c.reset();
  if (ok && total != size) {
    ESP_LOGE(TAG, "Got %u of %u bytes", static_cast<unsigned>(total), static_cast<unsigned>(size));
    ok = false;
  }
  sha.calculate();
  md5.calculate();
  sha.get_hex(sha_hex);
  md5.get_hex(md5_hex);
  return ok;
}

void RidSnifferUpdate::flash_task_(void *arg) {
  auto *job = static_cast<FlashJob *>(arg);
  RidSnifferUpdate *self = job->self;
  char sha_hex[65], md5_hex[33], rom_md5[33];

  // Pass 1: download and check before touching the sniffer.
  ESP_LOGI(TAG, "Checking %s (%u bytes)", job->url.c_str(), static_cast<unsigned>(job->size));
  if (!self->download_(job->url, job->size, nullptr, sha_hex, md5_hex, 0, 25)) {
    job->error = "download failed";
  } else if (!hex_equal(sha_hex, job->sha256.c_str())) {
    ESP_LOGE(TAG, "SHA-256 mismatch: got %s, manifest %s", sha_hex, job->sha256.c_str());
    job->error = "image does not match the manifest";
  }

  if (job->error == nullptr) {
    RomLoader loader(self->parent_->get_uart(), self->en_, self->boot_);
    self->parent_->set_paused(true);
    uint32_t chip_id = 0;
    uint32_t want_id = chip_id_for(job->chip);
    // An ESP32-S3 sniffer reboots itself into the ROM loader on `download`
    // (FORCE_DOWNLOAD_BOOT), so no EN/BOOT wires are needed. The wires stay a
    // fallback, and the only way into a sniffer that no longer runs its app.
    bool soft = false;
    bool in_loader = false;
    if (want_id == rom::CHIP_ID_ESP32S3 && self->parent_->is_sniffer_online()) {
      ESP_LOGI(TAG, "Asking the sniffer to reboot into its ROM loader");
      self->parent_->send_command("download");
      delay(500);
      in_loader = soft = loader.sync(20);
    }
    if (!in_loader && loader.has_pins()) {
      ESP_LOGI(TAG, "Resetting the sniffer into its ROM loader with EN/BOOT");
      in_loader = loader.enter_by_pins();
    }
    if (!in_loader) {
      job->error = loader.has_pins() ? "sniffer ROM loader not reachable (EN/BOOT wiring?)"
                                     : "sniffer did not enter its ROM loader; is the bridge -> sniffer RX line blocked? (docs/hardware.md, shared UART0)";
    } else if (!loader.read_chip_id(chip_id) || (want_id != 0 && chip_id != want_id)) {
      ESP_LOGE(TAG, "Chip ID %u, expected %u for %s", static_cast<unsigned>(chip_id),
               static_cast<unsigned>(want_id), job->chip.c_str());
      job->error = "sniffer chip does not match the image";
    } else if (self->flash_baud_ != RUN_BAUD && !loader.change_baud(self->flash_baud_)) {
      job->error = "baud rate change failed";
    } else if (!loader.spi_attach()) {
      job->error = "SPI attach failed";
    } else if (!loader.flash_begin(job->size, 0)) {
      job->error = "flash erase failed";
    } else if (!self->download_(job->url, job->size, &loader, sha_hex, md5_hex, 25, 95)) {
      job->error = "flashing failed; the ROM loader is intact, retry";
    } else if (!hex_equal(sha_hex, job->sha256.c_str())) {
      job->error = "second download differs from the manifest; retry";
    } else if (!loader.flash_md5(0, job->size, rom_md5) || !hex_equal(rom_md5, md5_hex)) {
      ESP_LOGE(TAG, "Flash MD5 %s, expected %s", rom_md5, md5_hex);
      job->error = "flash verification failed; retry";
    }
    if (in_loader)
      loader.reset_to_app(RUN_BAUD, soft);
    self->parent_->set_paused(false);
  }

  if (job->error == nullptr)
    ESP_LOGI(TAG, "Sniffer flashed and verified; waiting for hello");
  self->defer([job]() {
    job->self->finish_(job->error);
    delete job;
  });
  vTaskDelete(nullptr);
}

void RidSnifferUpdate::finish_(const char *error) {
  this->busy_.store(false);
  this->update_info_.has_progress = false;
  this->update_info_.progress = 0;
  if (error != nullptr) {
    ESP_LOGE(TAG, "Sniffer update failed: %s", error);
    this->status_set_error();
    // Shown as the release summary in the Home Assistant update dialog.
    this->update_info_.summary = std::string("Last update failed: ") + error;
  } else {
    this->status_clear_error();
    this->update_info_.summary.clear();
    // The new `hello` updates current_version; ask for it in case the boot one was missed.
    this->set_timeout("rid_info", 3000, [this]() { this->parent_->send_command("info"); });
  }
  this->refresh_state_();
}

}  // namespace rid_bridge
}  // namespace esphome
