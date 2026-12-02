🇵🇱 [Wersja polska](#wersja-polska)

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

### `hello`: after boot and on `info`

```json
{"t":"hello","s":0,"proto":1,"fw":"0.1.0","chip":"esp32s3","board":"generic","reset":"poweron"}
```

`board` is `generic`, or the name of a board-specific build (`xiao` for the
Seeed XIAO ESP32-C6 with its RF switch set to U.FL). The bridge uses `chip` and
`board` to pick the matching image from the release manifest.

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

### `pong`: answer to `ping`

```json
{"t":"pong","s":45}
```

### `lost`: drone timed out

```json
{"t":"lost","s":43,"key":"60601f0a1b2c"}
```

### `stat`: every 10 s

```json
{"t":"stat","s":44,"up":3600,"drones":1,"rx":{"wifi_beacon":0,"wifi_nan":812,"ble_legacy":0,"ble_lr":0},
 "raw":{"wifi_mgmt":52310,"ble_adv":9120},"heap":182344,"fw":"0.1.3","chip":"esp32s3","board":"generic"}
```

`fw`, `chip` and `board` (since 0.1.3) repeat the identity from `hello`, so a
bridge that missed `hello` still learns the sniffer version within 10 s.

`rx` counts decoded Remote ID frames per transport. `raw` counts everything the
radios saw (Wi-Fi management frames, complete BLE advertising reports), Remote ID
or not; if `raw` stays at 0 the radio or antenna is the problem, if `raw` grows
but `rx` does not, nothing nearby sends Remote ID that the sniffer can decode.

## Bridge → sniffer

| Frame | Effect |
|---|---|
| `{"t":"ping","s":n}` | Sniffer answers `{"t":"pong","s":m}` |
| `{"t":"info","s":n}` | Sniffer sends `hello` again (a bridge that restarted later learns fw, chip and board) |
| `{"t":"download","s":n}` | ESP32-S3 only (0.1.3+): reboots into the ROM serial loader (sets `FORCE_DOWNLOAD_BOOT`); the bridge clears the flag when it is done |
| `{"t":"reboot","s":n}` | Software restart |
| `{"t":"cfg","s":n, ...}` | Runtime config (reserved for: channel plan, RSSI floor, enabled transports) |

Unknown types are ignored.

## Firmware update

The sniffer has no OTA code. The bridge updates it through the ROM bootloader
(`update` platform of `rid_bridge`, see the README):

1. Every 6 h, and on demand, the bridge reads `manifest.json` of the latest
   GitHub release and picks the image for the sniffer's `chip` and `board`
   (from `hello`). Home Assistant shows an update entity.
2. The user presses *Install*. Nothing happens on its own.
3. **First download:** the image is streamed and hashed. If the SHA-256 or
   size does not match the manifest, the update stops before the sniffer is
   touched.
4. An ESP32-S3 sniffer gets `download` and reboots into its ROM loader; with
   EN/BOOT wired (or if that fails) the bridge holds BOOT low and pulses EN
   instead. Then it syncs with the ROM loader. It
   checks the chip ID against the image (`GET_SECURITY_INFO`), switches to
   460800 baud, erases and **downloads a second time**, writing 1 KB blocks
   (`esphome-rid-sniffer-<chip>[-<board>]-v<version>.bin`, offset `0x0`).
5. The ROM's MD5 of the written region must equal the MD5 of the bytes sent.
6. The bridge clears `FORCE_DOWNLOAD_BOOT` (S3), resets the sniffer (EN pulse,
   or an RTC system reset through the ROM's `WRITE_REG` without wires) and
   asks for `hello`; the entity shows the new version.

Without EN/BOOT a sniffer whose app no longer starts cannot be reached from
the bridge; flash it over USB once (see docs/testing.md).

A 4 MB bridge cannot stage a 0.85 MB image next to two ESPHome OTA slots,
hence the two downloads. A failed transfer leaves the ROM loader intact: press
*Install* again. A sniffer whose version is unknown (no `hello`) is always
offered the update, which is the recovery path for a sniffer that stays silent.

### `manifest.json`

```json
{
  "name": "esphome-rid-sniffer",
  "version": "0.1.0",
  "builds": [
    {"chip": "esp32s3", "board": "generic", "file": "esphome-rid-sniffer-esp32s3-v0.1.0.bin",
     "offset": 0, "size": 874512, "sha256": "…"},
    {"chip": "esp32c6", "board": "generic", "file": "esphome-rid-sniffer-esp32c6-v0.1.0.bin",
     "offset": 0, "size": 851234, "sha256": "…"},
    {"chip": "esp32c6", "board": "xiao", "file": "esphome-rid-sniffer-esp32c6-xiao-v0.1.0.bin",
     "offset": 0, "size": 851234, "sha256": "…"}
  ]
}
```

Download URLs: `https://github.com/<owner>/esphome-rid/releases/latest/download/<file>`.

---

## Wersja polska

[↑ English version](#sniffer--bridge-uart-protocol-v1)

# Protokół UART sniffer ↔ bridge (v1)

Sniffer i bridge ESPHome dzielą jeden UART: **UART0** sniffera, czyli te same
piny, których używa bootloader ROM ESP32. Zwykła komunikacja i wgrywanie
firmware'u idą tymi samymi przewodami.

### Warstwa fizyczna

| Sygnał | Sniffer | Bridge (ESPHome) |
|---|---|---|
| Dane sniffer → bridge | U0TXD | dowolny GPIO RX |
| Dane bridge → sniffer | U0RXD | dowolny GPIO TX |
| Reset | EN | GPIO, open-drain, stan niski = reset |
| Tryb startu | GPIO0 (S3) / GPIO9 (C6) | GPIO, open-drain, stan niski przy resecie = tryb pobierania ROM |
| Masa | GND | GND |

Logika 3,3 V, 8N1, domyślnie **115200 bodów** (zgodnie z logiem startowym ROM;
ruch jest niewielki). Krótkie przewody w jednej skrzynce, więc bez RS-485.

### Ramkowanie

Jedna ramka na linię:

```
<json>*<crc>\n
```

- `<json>` to jednolinijkowy obiekt JSON bez znaku `*` poza napisami (w praktyce
  także wewnątrz nich).
- `<crc>` to CRC-16/CCITT-FALSE (wielomian 0x1021, start 0xFFFF, bez odbicia,
  bez końcowego XOR) z bajtów `<json>`, zapisane jako 4 wielkie cyfry hex.
- Odbiornik odrzuca linie bez poprawnego CRC. W ten sposób odpada też log
  startowy ROM, który układ wypisuje na UART0 po każdym resecie.
- Maksymalna długość linii: 768 bajtów.

Każdy obiekt JSON ma `"t"` (typ) i `"s"` (numer sekwencyjny, uint32, z
przepełnieniem, osobny licznik dla każdego kierunku). Przerwa w `s` oznacza
zgubione ramki.

Wartość kontrolna: CRC napisu ASCII `123456789` to `29B1`.

### Sniffer → bridge

#### `hello`: po starcie i na `info`

```json
{"t":"hello","s":0,"proto":1,"fw":"0.1.0","chip":"esp32s3","board":"generic","reset":"poweron"}
```

`board` to `generic` albo nazwa wersji dla konkretnej płytki (`xiao` dla Seeed
XIAO ESP32-C6 z przełącznikiem RF ustawionym na U.FL). Bridge wybiera obraz
z manifestu release'u na podstawie `chip` i `board`.

#### `drone`: zebrany stan jednego statku powietrznego, maksymalnie 1 Hz na drona

Przykład jak w wersji angielskiej powyżej.

| Pole | Znaczenie |
|---|---|
| `key` | Klucz śledzenia: MAC nadajnika bez dwukropków. Nadajniki BLE mogą zmieniać losowe adresy, więc ten sam dron może pojawić się pod nowym kluczem |
| `src` | `wifi_beacon`, `wifi_nan`, `ble_legacy` (BLE 4 legacy i BLE 5 extended na PHY 1M), `ble_lr` (BLE 5 Coded PHY) |
| `id`, `id_type`, `ua_type` | Z wiadomości Basic ID (wartości wyliczeniowe ASTM F3411) |
| `lat`,`lon`,`alt_geo`,`alt_baro`,`h`,`h_ref` | Wiadomość Location/Vector; `h` = wysokość, `h_ref` 0 = nad punktem startu, 1 = nad terenem |
| `spd`,`vspd`,`hdg`,`status` | Wiadomość Location/Vector |
| `op_*` | Wiadomość System (pozycja operatora) i Operator ID |
| `desc` | Tekst Self-ID |
| `age` | Sekundy od ostatniej odebranej ramki tego drona |

Pola, których dron jeszcze nie wysłał, są pomijane, a nie zerowane.

#### `pong`: odpowiedź na `ping`

#### `lost`: dron zniknął po przekroczeniu czasu

```json
{"t":"lost","s":43,"key":"60601f0a1b2c"}
```

#### `stat`: co 10 s

```json
{"t":"stat","s":44,"up":3600,"drones":1,"rx":{"wifi_beacon":0,"wifi_nan":812,"ble_legacy":0,"ble_lr":0},
 "raw":{"wifi_mgmt":52310,"ble_adv":9120},"heap":182344,"fw":"0.1.3","chip":"esp32s3","board":"generic"}
```

`fw`, `chip` i `board` (od 0.1.3) powtarzają tożsamość z `hello`, więc bridge,
który przegapił `hello`, i tak pozna wersję sniffera w ciągu 10 s.

`rx` liczy zdekodowane ramki Remote ID dla każdego transportu. `raw` liczy wszystko,
co radio zobaczyło (ramki zarządzające Wi-Fi, pełne raporty rozgłoszeń BLE), Remote ID
czy nie. Jeśli `raw` stoi na 0, winne jest radio albo antena; jeśli `raw` rośnie, a `rx`
nie, w pobliżu nikt nie nadaje Remote ID, które sniffer potrafi zdekodować.

### Bridge → sniffer

| Ramka | Działanie |
|---|---|
| `{"t":"ping","s":n}` | Sniffer odpowiada `{"t":"pong","s":m}` |
| `{"t":"info","s":n}` | Sniffer wysyła ponownie `hello` (bridge zrestartowany później poznaje fw, chip i płytkę) |
| `{"t":"download","s":n}` | Tylko ESP32-S3 (0.1.3+): restart do bootloadera ROM (ustawia `FORCE_DOWNLOAD_BOOT`); bridge kasuje tę flagę po zakończeniu |
| `{"t":"reboot","s":n}` | Programowy restart |
| `{"t":"cfg","s":n, ...}` | Konfiguracja w locie (zarezerwowane: plan kanałów, próg RSSI, włączone transporty) |

Nieznane typy są ignorowane.

### Aktualizacja firmware'u

Sniffer nie ma kodu OTA. Bridge aktualizuje go przez bootloader ROM
(platforma `update` komponentu `rid_bridge`, opis w README):

1. Co 6 h i na żądanie bridge czyta `manifest.json` najnowszego release'u na
   GitHubie i wybiera obraz dla `chip` i `board` sniffera (z `hello`). Home
   Assistant pokazuje encję aktualizacji.
2. Użytkownik naciska *Zainstaluj*. Samo nic się nie dzieje.
3. **Pierwsze pobranie:** obraz idzie strumieniem przez SHA-256. Jeśli hash
   albo rozmiar nie zgadza się z manifestem, aktualizacja kończy się, zanim
   sniffer zostanie dotknięty.
4. Sniffer ESP32-S3 dostaje `download` i sam restartuje się do bootloadera
   ROM; przy podłączonych EN/BOOT (albo gdy to się nie uda) bridge trzyma BOOT
   nisko i podaje impuls na EN. Potem synchronizuje się z bootloaderem ROM. Sprawdza ID układu względem obrazu
   (`GET_SECURITY_INFO`), przechodzi na 460800 bodów, kasuje flash i **pobiera
   obraz drugi raz**, zapisując bloki po 1 KB
   (`esphome-rid-sniffer-<chip>[-<board>]-v<version>.bin`, offset `0x0`).
5. MD5 zapisanego obszaru policzone przez ROM musi się zgadzać z MD5
   wysłanych bajtów.
6. Bridge kasuje `FORCE_DOWNLOAD_BOOT` (S3), resetuje sniffer (impuls na EN
   albo, bez przewodów, reset systemu przez rejestr RTC komendą `WRITE_REG`
   ROM-u) i prosi o `hello`; encja pokazuje nową wersję.

Bez EN/BOOT sniffera, którego aplikacja już nie startuje, bridge nie
dosięgnie; wtedy trzeba go raz wgrać po USB (docs/testing.md).

Bridge z 4 MB flasha nie zmieści obrazu 0,85 MB obok dwóch slotów OTA
ESPHome, stąd dwa pobrania. Nieudany transfer zostawia bootloader ROM
nietknięty: wystarczy ponownie nacisnąć *Zainstaluj*. Sniffer o nieznanej
wersji (bez `hello`) zawsze dostaje propozycję aktualizacji, to droga ratunku
dla sniffera, który milczy.

#### `manifest.json`

Format jak w wersji angielskiej powyżej. Adresy pobierania:
`https://github.com/<owner>/esphome-rid/releases/latest/download/<plik>`.
