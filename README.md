# esphome-rid

Passive drone detector for Home Assistant based on **Direct Remote ID**
(ASTM F3411 / ASD-STAN EN 4709-002). An outdoor box with two ESP32 boards:

- **Sniffer**: a dedicated ESP-IDF firmware that listens for Remote ID over
  Wi-Fi beacon, Wi-Fi NAN, BLE 4 legacy and BLE 5 Long Range. Its radio
  never joins a network.
- **Bridge**: an ESPHome device on your Wi-Fi. It reads the sniffer over UART,
  exposes entities and events to Home Assistant, and reflashes the sniffer
  from GitHub releases through the ESP32 ROM bootloader.

> Status: **early development.** The sniffer receives and decodes Wi-Fi beacon,
> Wi-Fi NAN and BLE (legacy, extended, Coded PHY) Remote ID and reports it over
> UART; decoding is unit-tested on the host, but not yet field-tested with a
> real drone. The sniffer updater in the bridge is work in progress.

## Architecture

```
 antenna (U.FL)
     │
 ┌───┴──────────────┐  UART0 TX/RX   ┌──────────────────┐   Wi-Fi   ┌────────────────┐
 │ sniffer          │◄──────────────►│ bridge (ESPHome) │◄─────────►│ Home Assistant │
 │ ESP32-S3 / C6    │◄── EN, BOOT ───│ ESP32-S3         │           └────────────────┘
 │ ESP-IDF firmware │                │ rid_bridge       │── HTTPS ──► GitHub releases
 └──────────────────┘                └──────────────────┘            (sniffer images)
```

Why two boards: a single ESP32 radio cannot hop channels in promiscuous mode and
keep a stable Wi-Fi connection at the same time. Splitting the job keeps the
sniffer's radio fully dedicated to listening.

Why the ROM bootloader for updates: the sniffer needs no Wi-Fi credentials and
no OTA code, and a broken sniffer firmware can always be reflashed without
opening the box.

## Repository layout

| Path | What |
|---|---|
| `sniffer/` | ESP-IDF project of the sniffer (targets `esp32s3`, `esp32c6`) |
| `sniffer/components/opendroneid/` | Wrapper around [opendroneid-core-c](https://github.com/opendroneid/opendroneid-core-c) (git submodule) |
| `sniffer/test_host/` | Host-side unit tests |
| `components/rid_bridge/` | ESPHome external component for the bridge |
| `example/` | Example ESPHome configuration |
| `docs/protocol.md` | UART protocol and release manifest |
| `tools/` | Release helpers |

## Using the ESPHome component

```yaml
external_components:
  - source: github://RadzuPL/esphome-rid

uart:
  id: sniffer_uart
  tx_pin: GPIO5
  rx_pin: GPIO6
  baud_rate: 115200

rid_bridge:
  uart_id: sniffer_uart
  drone_count:
    name: Drones in range
  sniffer_version:
    name: Sniffer firmware
  sniffer_online:
    name: Sniffer online
  on_drone:
    - homeassistant.event:
        event: esphome.rid_drone
        data:
          payload: !lambda "return x;"
```

Each `esphome.rid_drone` event carries the drone's JSON (see
[docs/protocol.md](docs/protocol.md)); use `{{ trigger.event.data.payload | from_json }}`
in automations.

## Building the sniffer

```sh
git clone --recursive https://github.com/RadzuPL/esphome-rid
cd esphome-rid/sniffer
idf.py set-target esp32s3   # or esp32c6
idf.py build flash
```

ESP-IDF 5.5 is used in CI.

## Releases

Pushing a tag `vX.Y.Z` builds merged images for every target and publishes a
GitHub release with `esphome-rid-sniffer-<chip>.bin` and `manifest.json`
(version, size, SHA-256). The bridge reads `releases/latest/download/manifest.json`.

## Legal

Receiving Remote ID broadcasts is passive. Check local regulations before
transmitting anything, including Remote ID test beacons.

## License

Apache License 2.0, see [LICENSE](LICENSE) and [NOTICE](NOTICE).
