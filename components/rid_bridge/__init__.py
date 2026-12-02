# SPDX-License-Identifier: Apache-2.0
"""ESPHome bridge for the esphome-rid sniffer (see docs/protocol.md)."""

from esphome import automation
import esphome.codegen as cg
from esphome.components import binary_sensor, sensor, text_sensor, uart
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    CONF_TRIGGER_ID,
    DEVICE_CLASS_CONNECTIVITY,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
)

CODEOWNERS = ["@RadzuPL"]
DEPENDENCIES = ["uart"]
AUTO_LOAD = ["json", "sensor", "text_sensor", "binary_sensor"]

CONF_DRONE_COUNT = "drone_count"
CONF_SNIFFER_VERSION = "sniffer_version"
CONF_SNIFFER_ONLINE = "sniffer_online"
CONF_FRAMES_BAD = "frames_bad"
CONF_ON_DRONE = "on_drone"
CONF_ON_LOST = "on_lost"

rid_bridge_ns = cg.esphome_ns.namespace("rid_bridge")
RidBridge = rid_bridge_ns.class_("RidBridge", cg.Component, uart.UARTDevice)
DroneTrigger = rid_bridge_ns.class_(
    "DroneTrigger", automation.Trigger.template(cg.std_string)
)
LostTrigger = rid_bridge_ns.class_(
    "LostTrigger", automation.Trigger.template(cg.std_string)
)

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(RidBridge),
            cv.Optional(CONF_DRONE_COUNT): sensor.sensor_schema(
                icon="mdi:quadcopter",
                accuracy_decimals=0,
                state_class=STATE_CLASS_MEASUREMENT,
            ),
            cv.Optional(CONF_SNIFFER_VERSION): text_sensor.text_sensor_schema(
                icon="mdi:chip",
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            ),
            cv.Optional(CONF_SNIFFER_ONLINE): binary_sensor.binary_sensor_schema(
                device_class=DEVICE_CLASS_CONNECTIVITY,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            ),
            cv.Optional(CONF_FRAMES_BAD): sensor.sensor_schema(
                icon="mdi:alert-circle-outline",
                accuracy_decimals=0,
                state_class=STATE_CLASS_TOTAL_INCREASING,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            ),
            cv.Optional(CONF_ON_DRONE): automation.validate_automation(
                {cv.GenerateID(CONF_TRIGGER_ID): cv.declare_id(DroneTrigger)}
            ),
            cv.Optional(CONF_ON_LOST): automation.validate_automation(
                {cv.GenerateID(CONF_TRIGGER_ID): cv.declare_id(LostTrigger)}
            ),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA)
)

FINAL_VALIDATE_SCHEMA = uart.final_validate_device_schema(
    "rid_bridge",
    baud_rate=115200,
    require_rx=True,
    require_tx=True,
    data_bits=8,
    parity="NONE",
    stop_bits=1,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)

    if conf := config.get(CONF_DRONE_COUNT):
        cg.add(var.set_drone_count_sensor(await sensor.new_sensor(conf)))
    if conf := config.get(CONF_SNIFFER_VERSION):
        cg.add(var.set_version_text_sensor(await text_sensor.new_text_sensor(conf)))
    if conf := config.get(CONF_SNIFFER_ONLINE):
        cg.add(var.set_online_binary_sensor(await binary_sensor.new_binary_sensor(conf)))
    if conf := config.get(CONF_FRAMES_BAD):
        cg.add(var.set_frames_bad_sensor(await sensor.new_sensor(conf)))

    for conf in config.get(CONF_ON_DRONE, []):
        trigger = cg.new_Pvariable(conf[CONF_TRIGGER_ID], var)
        await automation.build_automation(trigger, [(cg.std_string, "x")], conf)
    for conf in config.get(CONF_ON_LOST, []):
        trigger = cg.new_Pvariable(conf[CONF_TRIGGER_ID], var)
        await automation.build_automation(trigger, [(cg.std_string, "x")], conf)
