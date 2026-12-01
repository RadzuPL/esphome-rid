# SPDX-License-Identifier: Apache-2.0
"""One GPS device_tracker per drone, created on the first frame and removed
when the bridge reports the drone lost or it goes quiet for `timeout` s.

Entities have no unique_id on purpose: drones come and go, and registry
entries for every drone ever seen would pile up forever.
"""

from __future__ import annotations

from datetime import timedelta
import json
import logging
import time
from typing import Any

from homeassistant.components.device_tracker import SourceType, TrackerEntity
from homeassistant.config_entries import ConfigEntry
from homeassistant.core import Event, HomeAssistant, callback
from homeassistant.helpers.entity_platform import AddEntitiesCallback
from homeassistant.helpers.event import async_track_time_interval
from homeassistant.util import slugify

from .const import (
    CONF_TIMEOUT,
    DEFAULT_TIMEOUT,
    EVENT_DRONE,
    EVENT_LOST,
    EVENT_NEW_DRONE,
)

_LOGGER = logging.getLogger(__name__)

# Frame keys copied to attributes, with their attribute names.
_ATTRS = {
    "id": "drone_id",
    "id_type": "id_type",
    "ua_type": "ua_type",
    "status": "status",
    "alt_geo": "altitude",
    "alt_baro": "altitude_baro",
    "h": "height",
    "h_ref": "height_ref",
    "spd": "speed",
    "vspd": "vertical_speed",
    "hdg": "heading",
    "rssi": "rssi",
    "src": "source",
    "op_id": "operator_id",
    "op_lat": "operator_latitude",
    "op_lon": "operator_longitude",
    "op_alt": "operator_altitude",
    "desc": "description",
}


def parse_frame(data: dict[str, Any]) -> dict[str, Any] | None:
    """Return the drone frame from an esphome.rid_drone event, or None."""
    payload = data.get("payload")
    if isinstance(payload, str):
        try:
            payload = json.loads(payload)
        except ValueError:
            return None
    if not isinstance(payload, dict) or not payload.get("key"):
        return None
    return payload


async def async_setup_entry(
    hass: HomeAssistant, entry: ConfigEntry, async_add_entities: AddEntitiesCallback
) -> None:
    timeout = entry.options.get(CONF_TIMEOUT, DEFAULT_TIMEOUT)
    drones: dict[str, DroneTracker] = {}

    @callback
    def _drop(key: str) -> None:
        if (ent := drones.pop(key, None)) is not None:
            hass.async_create_task(ent.async_remove(force_remove=True))

    @callback
    def _on_drone(event: Event) -> None:
        frame = parse_frame(event.data)
        if frame is None:
            _LOGGER.debug("ignoring malformed rid_drone event: %s", event.data)
            return
        key = str(frame["key"])
        if (ent := drones.get(key)) is not None:
            ent.update_frame(frame)
            return
        ent = DroneTracker(key, frame)
        drones[key] = ent
        async_add_entities([ent])
        hass.bus.async_fire(
            EVENT_NEW_DRONE,
            {
                "key": key,
                "drone_id": frame.get("id"),
                "entity_id": ent.entity_id,
                "latitude": ent.latitude,
                "longitude": ent.longitude,
                "rssi": frame.get("rssi"),
                "operator_id": frame.get("op_id"),
            },
        )

    @callback
    def _on_lost(event: Event) -> None:
        if key := event.data.get("key"):
            _drop(str(key))

    @callback
    def _expire(_now: Any) -> None:
        cutoff = time.monotonic() - timeout
        for key in [k for k, e in drones.items() if e.last_seen < cutoff]:
            _drop(key)

    entry.async_on_unload(hass.bus.async_listen(EVENT_DRONE, _on_drone))
    entry.async_on_unload(hass.bus.async_listen(EVENT_LOST, _on_lost))
    entry.async_on_unload(
        async_track_time_interval(hass, _expire, timedelta(seconds=10))
    )


class DroneTracker(TrackerEntity):
    """A drone seen over Remote ID."""

    _attr_has_entity_name = False
    _attr_should_poll = False
    _attr_icon = "mdi:quadcopter"

    def __init__(self, key: str, frame: dict[str, Any]) -> None:
        self._key = key
        self._object_id = "drone_" + slugify(key)
        self.entity_id = f"device_tracker.{self._object_id}"
        self._frame: dict[str, Any] = {}
        self.last_seen = 0.0
        self._set(frame)

    def _set(self, frame: dict[str, Any]) -> None:
        # Keep fields a frame left out (e.g. operator data comes in bursts).
        self._frame.update(frame)
        self.last_seen = time.monotonic()
        self._attr_name = f"Dron {self._frame.get('id') or self._key}"

    @callback
    def update_frame(self, frame: dict[str, Any]) -> None:
        self._set(frame)
        if self.hass is not None:
            self.async_write_ha_state()

    @property
    def source_type(self) -> SourceType:
        return SourceType.GPS

    def _coord(self, name: str) -> float | None:
        lat, lon = self._frame.get("lat"), self._frame.get("lon")
        if not isinstance(lat, (int, float)) or not isinstance(lon, (int, float)):
            return None
        if lat == 0 and lon == 0:  # no position fix yet
            return None
        return float(lat if name == "lat" else lon)

    @property
    def latitude(self) -> float | None:
        return self._coord("lat")

    @property
    def longitude(self) -> float | None:
        return self._coord("lon")

    @property
    def location_accuracy(self) -> float:
        return 10.0

    @property
    def extra_state_attributes(self) -> dict[str, Any]:
        attrs = {"key": self._key}
        for src, dst in _ATTRS.items():
            if src in self._frame:
                attrs[dst] = self._frame[src]
        return attrs
