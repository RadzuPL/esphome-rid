// SPDX-License-Identifier: Apache-2.0
#include "rid_bridge.h"

#include <cstdio>

#include "esphome/components/json/json_util.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome {
namespace rid_bridge {

static const char *const TAG = "rid_bridge";
static const size_t MAX_LINE = 768;
static const uint32_t ONLINE_TIMEOUT_MS = 30000;  // `stat` comes every 10 s
static const uint32_t INFO_RETRY_MS = 30000;     // ask for `hello` again while the version is unknown

uint16_t crc16_ccitt_false(const uint8_t *data, size_t len) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < len; i++) {
    crc ^= static_cast<uint16_t>(data[i]) << 8;
    for (int b = 0; b < 8; b++)
      crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x1021) : static_cast<uint16_t>(crc << 1);
  }
  return crc;
}

bool parse_frame(const std::string &line, std::string &json) {
  size_t len = line.size();
  while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n'))
    len--;
  // The S3 sniffer glitches one byte onto TX when the app takes UART0 over from
  // the ROM, and that byte lands in front of the boot `hello`. Start at the
  // first '{'; the CRC still rejects anything that is not a whole frame.
  size_t start = line.find('{');
  if (start == std::string::npos || start >= len)
    return false;
  if (len - start < 7 || line[len - 5] != '*')
    return false;
  uint16_t want = 0;
  for (size_t i = len - 4; i < len; i++) {
    char c = line[i];
    int v = (c >= '0' && c <= '9') ? c - '0' : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : -1;
    if (v < 0)
      return false;
    want = static_cast<uint16_t>((want << 4) | v);
  }
  if (crc16_ccitt_false(reinterpret_cast<const uint8_t *>(line.data() + start), len - 5 - start) != want)
    return false;
  json.assign(line, start, len - 5 - start);
  return true;
}

void RidBridge::setup() {
  if (this->online_ != nullptr)
    this->online_->publish_initial_state(false);
  this->buf_.reserve(MAX_LINE);
}

void RidBridge::loop() {
  if (this->paused_.load())
    return;  // the updater owns the UART
  // A bridge that restarted after the sniffer never saw its boot `hello`: ask for it.
  if (this->fw_.empty() && this->last_rx_ms_ != 0 &&
      (this->last_info_ms_ == 0 || millis() - this->last_info_ms_ > INFO_RETRY_MS)) {
    this->last_info_ms_ = millis();
    this->send_command("info");
  }
  uint8_t c;
  while (this->available() && this->read_byte(&c)) {
    if (c == '\n') {
      if (!this->discard_)
        this->handle_line_(this->buf_);
      this->buf_.clear();
      this->discard_ = false;
    } else if (this->discard_) {
      continue;
    } else if (this->buf_.size() < MAX_LINE) {
      this->buf_.push_back(static_cast<char>(c));
    } else {
      // Overlong line (e.g. boot log without newline): drop it up to the next '\n'.
      this->buf_.clear();
      this->discard_ = true;
      this->frames_bad_++;
      ESP_LOGD(TAG, "Line longer than %u bytes dropped", static_cast<unsigned>(MAX_LINE));
    }
  }
  if (this->online_ != nullptr) {
    bool online = this->last_rx_ms_ != 0 && millis() - this->last_rx_ms_ < ONLINE_TIMEOUT_MS;
    this->online_->publish_state(online);  // publishes only on change
  }
}

void RidBridge::handle_line_(const std::string &line) {
  std::string json;
  if (!parse_frame(line, json)) {
    if (line.find('{') != std::string::npos) {
      this->frames_bad_++;
      ESP_LOGD(TAG, "Bad frame (CRC or format): %.80s", line.c_str());
    } else {
      ESP_LOGV(TAG, "Ignored line: %.80s", line.c_str());
    }
    return;
  }
  JsonDocument doc = json::parse_json(json);
  const char *type = doc["t"] | "";
  uint32_t seq = doc["s"] | 0u;
  if (*type == '\0') {
    this->frames_bad_++;
    return;
  }
  this->frames_ok_++;
  this->last_rx_ms_ = millis();

  bool is_hello = strcmp(type, "hello") == 0;
  if (is_hello)
    this->rx_seq_valid_ = false;  // sniffer restarted
  // `hello` always carries the identity; `stat` carries it too since 0.1.3, so a
  // missed `hello` no longer leaves the version unknown.
  const char *fw = doc["fw"] | "";
  if (*fw != '\0' && (is_hello || this->fw_ != fw)) {
    this->fw_ = fw;
    this->chip_ = doc["chip"] | "";
    this->board_ = doc["board"] | "generic";
    ESP_LOGI(TAG, "Sniffer: fw %s, chip %s, board %s (from %s, reset %s)", this->fw_.c_str(), this->chip_.c_str(),
             this->board_.c_str(), type, doc["reset"] | "-");
    if (this->version_ != nullptr)
      this->version_->publish_state(this->fw_);
    this->hello_cb_.call();
  }
  if (this->rx_seq_valid_ && seq != this->rx_seq_expected_)
    this->frames_lost_ += seq - this->rx_seq_expected_;
  this->rx_seq_expected_ = seq + 1;
  this->rx_seq_valid_ = true;

  if (strcmp(type, "drone") == 0) {
    this->drone_cb_.call(json);
  } else if (strcmp(type, "lost") == 0) {
    this->lost_cb_.call(std::string(doc["key"] | ""));
  } else if (strcmp(type, "stat") == 0) {
    if (this->drone_count_ != nullptr)
      this->drone_count_->publish_state(doc["drones"] | 0);
    if (this->frames_bad_sensor_ != nullptr)
      this->frames_bad_sensor_->publish_state(this->frames_bad_);
  }
}

void RidBridge::send_command(const std::string &type) {
  char json[64];
  snprintf(json, sizeof(json), "{\"t\":\"%s\",\"s\":%u}", type.c_str(), static_cast<unsigned>(this->tx_seq_++));
  char line[80];
  snprintf(line, sizeof(line), "%s*%04X\n", json, crc16_ccitt_false(reinterpret_cast<const uint8_t *>(json), strlen(json)));
  this->write_str(line);
}

void RidBridge::dump_config() {
  ESP_LOGCONFIG(TAG, "RID bridge");
  LOG_SENSOR("  ", "Drone count", this->drone_count_);
  LOG_TEXT_SENSOR("  ", "Sniffer version", this->version_);
  LOG_BINARY_SENSOR("  ", "Sniffer online", this->online_);
  LOG_SENSOR("  ", "Bad frames", this->frames_bad_sensor_);
}

}  // namespace rid_bridge
}  // namespace esphome
