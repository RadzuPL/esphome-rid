# SPDX-License-Identifier: Apache-2.0
"""Update entity that flashes the sniffer from a GitHub release.

update:
  - platform: rid_bridge
    name: Sniffer firmware
    # en_pin: GPIO25    # optional for an ESP32-S3 sniffer
    # boot_pin: GPIO26
"""

from esphome import pins
import esphome.codegen as cg
from esphome.components import update
from esphome.components.http_request import (
    CONF_HTTP_REQUEST_ID,
    HttpRequestComponent,
)
import esphome.config_validation as cv
from esphome.const import CONF_SOURCE
import esphome.final_validate as fv

from .. import RidBridge, rid_bridge_ns

DEPENDENCIES = ["rid_bridge", "http_request"]
AUTO_LOAD = ["json", "md5", "sha256"]
CODEOWNERS = ["@RadzuPL"]

CONF_RID_BRIDGE_ID = "rid_bridge_id"
CONF_EN_PIN = "en_pin"
CONF_BOOT_PIN = "boot_pin"
CONF_FLASH_BAUD_RATE = "flash_baud_rate"
CONF_SNIFFER_CHIP = "sniffer_chip"
CONF_SNIFFER_BOARD = "sniffer_board"

DEFAULT_SOURCE = (
    "https://github.com/RadzuPL/esphome-rid/releases/latest/download/manifest.json"
)

RidSnifferUpdate = rid_bridge_ns.class_(
    "RidSnifferUpdate", update.UpdateEntity, cg.PollingComponent
)

CONFIG_SCHEMA = (
    update.update_schema(RidSnifferUpdate, icon="mdi:chip")
    .extend(
        {
            cv.GenerateID(CONF_RID_BRIDGE_ID): cv.use_id(RidBridge),
            cv.GenerateID(CONF_HTTP_REQUEST_ID): cv.use_id(HttpRequestComponent),
            # Optional: an ESP32-S3 sniffer reboots into its ROM loader on command.
            # The wires are needed for an ESP32-C6 sniffer and to recover a
            # sniffer whose app no longer runs.
            cv.Optional(CONF_EN_PIN): pins.internal_gpio_output_pin_schema,
            cv.Optional(CONF_BOOT_PIN): pins.internal_gpio_output_pin_schema,
            cv.Optional(CONF_SOURCE, default=DEFAULT_SOURCE): cv.url,
            cv.Optional(CONF_FLASH_BAUD_RATE, default=460800): cv.one_of(
                115200, 230400, 460800, 921600, int=True
            ),
            # Only needed to recover a sniffer that never says `hello`.
            cv.Optional(CONF_SNIFFER_CHIP): cv.one_of("esp32s3", "esp32c6", lower=True),
            cv.Optional(CONF_SNIFFER_BOARD, default="generic"): cv.string_strict,
        }
    )
    .extend(cv.polling_component_schema("6h"))
)

# GitHub redirects every release download to a signed URL of ~900 characters.
# esp_http_client builds the request line in buffer_size_tx and fails with
# "HTTP_CLIENT: Out of buffer" when it does not fit (the default is 512).
MIN_BUFFER_SIZE_TX = 1536
CONF_BUFFER_SIZE_TX = "buffer_size_tx"


def _final_validate(config):
    http = fv.full_config.get().get("http_request", {})
    tx = http.get(CONF_BUFFER_SIZE_TX, 512)
    if tx < MIN_BUFFER_SIZE_TX:
        raise cv.Invalid(
            f"http_request {CONF_BUFFER_SIZE_TX} is {tx}; set it to at least "
            f"{MIN_BUFFER_SIZE_TX} (GitHub's signed download URLs are ~900 characters)"
        )
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    var = await update.new_update(config)
    await cg.register_component(var, config)
    await cg.register_parented(var, config[CONF_RID_BRIDGE_ID])
    http = await cg.get_variable(config[CONF_HTTP_REQUEST_ID])
    cg.add(var.set_http(http))
    if CONF_EN_PIN in config:
        cg.add(var.set_en_pin(await cg.gpio_pin_expression(config[CONF_EN_PIN])))
    if CONF_BOOT_PIN in config:
        cg.add(var.set_boot_pin(await cg.gpio_pin_expression(config[CONF_BOOT_PIN])))
    cg.add(var.set_source(config[CONF_SOURCE]))
    cg.add(var.set_flash_baud_rate(config[CONF_FLASH_BAUD_RATE]))
    if chip := config.get(CONF_SNIFFER_CHIP):
        cg.add(var.set_fallback_target(chip, config[CONF_SNIFFER_BOARD]))
