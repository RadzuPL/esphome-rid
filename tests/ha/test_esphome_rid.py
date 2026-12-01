# SPDX-License-Identifier: Apache-2.0
"""Tests for the esphome_rid custom integration (one tracker per drone)."""

import json

from freezegun.api import FrozenDateTimeFactory
from pytest_homeassistant_custom_component.common import (
    MockConfigEntry,
    async_capture_events,
    async_fire_time_changed,
)

from homeassistant.core import HomeAssistant

from custom_components.esphome_rid.const import DOMAIN, EVENT_NEW_DRONE

FRAME = {
    "t": "drone", "s": 3, "key": "9c9e6e437236", "src": "ble_legacy",
    "rssi": -43, "id": "TEST-ESPHOME-RID-01", "lat": 52.1, "lon": 21.0,
    "alt_geo": 130.0, "h": 30.0, "spd": 5.25, "hdg": 108, "op_id": "TEST-OPERATOR",
}
ENTITY = "device_tracker.drone_9c9e6e437236"


async def _setup(hass: HomeAssistant, options=None) -> MockConfigEntry:
    entry = MockConfigEntry(domain=DOMAIN, options=options or {})
    entry.add_to_hass(hass)
    assert await hass.config_entries.async_setup(entry.entry_id)
    await hass.async_block_till_done()
    return entry


def _drone(hass: HomeAssistant, **over) -> None:
    hass.bus.async_fire("esphome.rid_drone", {"payload": json.dumps({**FRAME, **over})})


async def test_drone_creates_tracker_and_fires_new_event(hass: HomeAssistant) -> None:
    await _setup(hass)
    new = async_capture_events(hass, EVENT_NEW_DRONE)
    _drone(hass)
    await hass.async_block_till_done()

    st = hass.states.get(ENTITY)
    assert st is not None
    assert st.attributes["latitude"] == 52.1
    assert st.attributes["longitude"] == 21.0
    assert st.attributes["drone_id"] == "TEST-ESPHOME-RID-01"
    assert st.attributes["operator_id"] == "TEST-OPERATOR"
    assert st.attributes["source_type"] == "gps"
    assert len(new) == 1 and new[0].data["entity_id"] == ENTITY

    # A second frame updates, it does not announce the drone again.
    _drone(hass, lat=52.2, rssi=-60)
    await hass.async_block_till_done()
    assert hass.states.get(ENTITY).attributes["latitude"] == 52.2
    assert len(new) == 1


async def test_no_fix_has_no_coordinates(hass: HomeAssistant) -> None:
    await _setup(hass)
    _drone(hass, lat=0.0, lon=0.0)
    await hass.async_block_till_done()
    assert "latitude" not in hass.states.get(ENTITY).attributes


async def test_lost_removes_tracker(hass: HomeAssistant) -> None:
    await _setup(hass)
    _drone(hass)
    await hass.async_block_till_done()
    hass.bus.async_fire("esphome.rid_lost", {"key": FRAME["key"]})
    await hass.async_block_till_done()
    assert hass.states.get(ENTITY) is None

    # It comes back as a new drone afterwards.
    new = async_capture_events(hass, EVENT_NEW_DRONE)
    _drone(hass)
    await hass.async_block_till_done()
    assert hass.states.get(ENTITY) is not None
    assert len(new) == 1


async def test_quiet_drone_expires(hass: HomeAssistant, freezer: FrozenDateTimeFactory) -> None:
    await _setup(hass, {"timeout": 30})
    _drone(hass)
    await hass.async_block_till_done()
    freezer.tick(45)
    async_fire_time_changed(hass)
    await hass.async_block_till_done()
    assert hass.states.get(ENTITY) is None


async def test_malformed_payload_is_ignored(hass: HomeAssistant) -> None:
    await _setup(hass)
    hass.bus.async_fire("esphome.rid_drone", {"payload": "{not json"})
    hass.bus.async_fire("esphome.rid_drone", {"payload": json.dumps({"t": "drone"})})
    await hass.async_block_till_done()
    assert hass.states.async_entity_ids("device_tracker") == []


async def test_unload_stops_listening(hass: HomeAssistant) -> None:
    entry = await _setup(hass)
    assert await hass.config_entries.async_unload(entry.entry_id)
    await hass.async_block_till_done()
    _drone(hass)
    await hass.async_block_till_done()
    assert hass.states.get(ENTITY) is None


async def test_config_flow_single_instance(hass: HomeAssistant) -> None:
    from homeassistant.config_entries import SOURCE_USER
    from homeassistant.data_entry_flow import FlowResultType

    res = await hass.config_entries.flow.async_init(DOMAIN, context={"source": SOURCE_USER})
    assert res["type"] is FlowResultType.FORM
    res = await hass.config_entries.flow.async_configure(res["flow_id"], {})
    assert res["type"] is FlowResultType.CREATE_ENTRY
    res = await hass.config_entries.flow.async_init(DOMAIN, context={"source": SOURCE_USER})
    assert res["type"] is FlowResultType.ABORT
    assert res["reason"] == "already_configured"
