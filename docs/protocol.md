# Sniffer ↔ bridge UART protocol (v1)

The sniffer and the ESPHome bridge share one UART: the sniffer's **UART0**, the
same pins the ESP32 ROM bootloader uses. Normal traffic and firmware flashing go
over the same wires.

## Physical layer

| Signal | Sniffer | Bridge (ESPHome) |
|---|---|---|
| Data sniffer → bridge | U0TXD | any RX GPIO |
| Data bridge → sniffer | U0RXD | any TX GPIO |
| Reset | EN | GPIO, open-drain, low = reset |
| Boot mode | GPIO0 (S3) / GPIO9 (C6) | GPIO, open-drain, low at reset = ROM download mode |
| Ground | GND | GND |

3.3 V logic, 8N1, **115200 baud** by default (fits the ROM boot log; the traffic
is small). Short wires inside one enclosure, so no RS-485.

## Framing

One frame per line:

```
<json>*<crc>\n
```

- `<json>` is a single-line JSON object with no `*` outside strings (and in
  practice none inside either).
- `<crc>` is the CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF, no reflection,
  no final XOR) of the `<json>` bytes, as 4 uppercase hex digits.
- The receiver drops lines without a valid CRC. That also discards the ROM
  boot log the chip prints on UART0 after every reset.
- Maximum line length: 768 bytes.

Every JSON object has `"t"` (type) and `"s"` (sequence number, uint32,
wrapping, separate counter per direction). A gap in `s` means lost frames.

Check value: CRC of the ASCII string `123456789` is `29B1`.

## Sniffer → bridge

### `hello`: once after boot

```json
{"t":"hello","s":0,"proto":1,"fw":"0.1.0","chip":"esp32s3","reset":"poweron"}
```

### `drone`: aggregated state of one aircraft, at most 1 Hz per drone

```json
{"t":"drone","s":42,"key":"60601f0a1b2c","src":"wifi_nan","rssi":-71,"ch":6,
 "id":"1581F5FKD229400002","id_type":1,"ua_type":2,
 "lat":52.2297001,"lon":21.0122001,"alt_geo":154.5,"alt_baro":150.0,"h":120.0,"h_ref":1,
 "spd":7.25,"vspd":0.5,"hdg":270,"status":2,
 "op_lat":52.2280001,"op_lon":21.0100001,"op_alt":110.0,"op_id":"POL...","desc":"",
 "age":0.4}
```

| Field | Meaning |
|---|---|
| `key` | Tracking key: transmitter MAC without colons. BLE transmitters may rotate random addresses, so the same drone can show up under a new key |
| `src` | `wifi_beacon`, `wifi_nan`, `ble_legacy` (BLE 4 legacy and BLE 5 extended on 1M PHY), `ble_lr` (BLE 5 Coded PHY) |
| `id`, `id_type`, `ua_type` | From Basic ID message (ASTM F3411 enums) |
| `lat`,`lon`,`alt_geo`,`alt_baro`,`h`,`h_ref` | Location/Vector message; `h` = height, `h_ref` 0 = takeoff, 1 = ground |
| `spd`,`vspd`,`hdg`,`status` | Location/Vector message |
| `op_*` | System message (operator position) and Operator ID |
| `desc` | Self-ID text |
| `age` | Seconds since the last received frame of this drone |

Fields the drone has not sent yet are omitted, not zero.

### `lost`: drone timed out

```json
{"t":"lost","s":43,"key":"60601f0a1b2c"}
```

### `stat`: every 10 s

```json
{"t":"stat","s":44,"up":3600,"drones":1,"rx":{"wifi_beacon":0,"wifi_nan":812,"ble_legacy":0,"ble_lr":0},
 "heap":182344,"temp":41.5}
```

## Bridge → sniffer

| Frame | Effect |
|---|---|
| `{"t":"ping","s":n}` | Sniffer answers `{"t":"pong","s":m}` |
| `{"t":"reboot","s":n}` | Software restart |
| `{"t":"cfg","s":n, ...}` | Runtime config (reserved for: channel plan, RSSI floor, enabled transports) |

Unknown types are ignored.

## Firmware update

The sniffer has no OTA code. The bridge updates it through the ROM bootloader:

1. Bridge downloads `manifest.json` from the latest GitHub release.
2. User confirms the update in Home Assistant.
3. Bridge holds BOOT low, pulses EN, and talks to the ROM loader
   (esp-serial-flasher).
4. The merged image (`esphome-rid-sniffer-<chip>.bin`, offset `0x0`) is streamed
   from the release URL straight into flash. SHA-256 is computed on the fly and
   compared with the manifest before the final reset. The ROM loader verifies
   each written block with MD5.
5. Bridge releases BOOT, pulses EN and waits for `hello` with the new `fw`.

A failed transfer leaves the ROM loader reachable; just retry.

### `manifest.json`

```json
{
  "name": "esphome-rid-sniffer",
  "version": "0.1.0",
  "builds": [
    {"chip": "esp32s3", "file": "esphome-rid-sniffer-esp32s3.bin", "offset": 0,
     "size": 412345, "sha256": "…"},
    {"chip": "esp32c6", "file": "esphome-rid-sniffer-esp32c6.bin", "offset": 0,
     "size": 401234, "sha256": "…"}
  ]
}
```

Download URLs: `https://github.com/<owner>/esphome-rid/releases/latest/download/<file>`.
