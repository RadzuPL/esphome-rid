# SPDX-License-Identifier: Apache-2.0
"""Constants for the ESPHome RID drones integration."""

DOMAIN = "esphome_rid"

# Events fired by the rid_bridge ESPHome component (homeassistant.event).
EVENT_DRONE = "esphome.rid_drone"
EVENT_LOST = "esphome.rid_lost"

# Event this integration fires the first time a drone shows up.
EVENT_NEW_DRONE = "esphome_rid_new_drone"

CONF_TIMEOUT = "timeout"
DEFAULT_TIMEOUT = 120  # seconds without a frame before a drone is dropped
