🇵🇱 [Wersja polska](#wersja-polska)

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
 │ ESP32-S3 / C6    │◄── EN, BOOT ───│ ESP32 / S3       │           └────────────────┘
 │ ESP-IDF firmware │                │ rid_bridge       │── HTTPS ──► GitHub releases
 └──────────────────┘                └──────────────────┘            (sniffer images)
```

Why two boards: a single ESP32 radio cannot hop channels in promiscuous mode and
keep a stable Wi-Fi connection at the same time. Splitting the job keeps the
sniffer's radio fully dedicated to listening.

Why the ROM bootloader for updates: the sniffer needs no Wi-Fi credentials and
no OTA code, and a broken sniffer firmware can always be reflashed without
opening the box.

Hardware: the sniffer needs an external antenna connector (ESP32-S3-WROOM-1U or
Seeed XIAO ESP32-C6). The bridge runs fine on a classic ESP32-WROOM-32U. Details,
wiring and antenna advice are in [docs/hardware.md](docs/hardware.md); the pin-to-pin table is
[here](docs/hardware.md#wiring-between-the-boards).

## Repository layout

| Path | What |
|---|---|
| `sniffer/` | ESP-IDF project of the sniffer (targets `esp32s3`, `esp32c6`) |
| `sniffer/components/opendroneid/` | Wrapper around [opendroneid-core-c](https://github.com/opendroneid/opendroneid-core-c) (git submodule) |
| `sniffer/test_host/` | Host-side unit tests |
| `components/rid_bridge/` | ESPHome external component for the bridge |
| `custom_components/esphome_rid/` | Home Assistant integration: one device tracker per drone |
| `example/` | Example ESPHome configs (`esphome-rid-esp32.yaml`, `esphome-rid-s3.yaml`) |
| `docs/hardware.md` | Board choice, wiring and antennas |
| `docs/protocol.md` | UART protocol and release manifest |
| `docs/testing.md` | Bench test with a fake drone and a phone app |
| `tools/rid-test-beacon/` | Fake drone transmitter for bench tests (any ESP32) |
| `tools/rid_monitor.py` | Readable view of the sniffer's UART output |
| `tools/make_manifest.py` | Release helper |

## Using the ESPHome component

```yaml
external_components:
  - source: github://RadzuPL/esphome-rid

uart:
  id: sniffer_uart
  tx_pin: GPIO17   # classic ESP32, see docs/hardware.md
  rx_pin: GPIO16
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

## Home Assistant: one tracker per drone

The bridge fires `esphome.rid_drone` (full frame as JSON in `payload`) and
`esphome.rid_lost` (`key`). The `esphome_rid` integration in
`custom_components/` turns them into one GPS `device_tracker.drone_<key>` per
drone, so every drone shows up on a map card. The entity disappears when the
bridge reports the drone lost or after 120 s without a frame (adjustable in
the integration options). Entities are not kept in the entity registry, so
drones that flew by once do not pile up.

The first frame of a new drone also fires `esphome_rid_new_drone` with
`key`, `drone_id`, `entity_id`, `latitude`, `longitude`, `rssi` and
`operator_id`. Trigger notifications from that event.

Install: copy `custom_components/esphome_rid` to `/config/custom_components/`
(or add this repository to HACS / the Marketplace once it is public), restart
Home Assistant, then *Settings → Devices & services → Add integration →
ESPHome RID drones*.

## Building the sniffer

```sh
git clone --recursive https://github.com/RadzuPL/esphome-rid
cd esphome-rid/sniffer
idf.py set-target esp32s3   # or esp32c6
idf.py build flash
# Seeed XIAO ESP32-C6 with an external antenna:
# idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.xiao_esp32c6" set-target esp32c6 build flash
```

ESP-IDF 5.5 is used in CI. To test without a drone, see
[docs/testing.md](docs/testing.md).

## Releases

Releases are automatic. The version lives in `sniffer/version.txt`. When a
change to it is merged into `main`, CI builds merged images for every target,
creates the tag `vX.Y.Z` and publishes a
GitHub release with `esphome-rid-sniffer-<chip>[-<board>].bin`, the test beacon
images `rid-test-beacon-<chip>.bin`, `manifest.json` (version, size, SHA-256) and
notes on which file goes on which board. Download:
[latest release](https://github.com/RadzuPL/esphome-rid/releases/latest). The bridge reads `releases/latest/download/manifest.json`.

## Legal

Receiving Remote ID broadcasts is passive. The test beacon in `tools/` is for
short, low-power bench tests only; check local regulations before transmitting
anything.

## License

Apache License 2.0, see [LICENSE](LICENSE) and [NOTICE](NOTICE).

---

## Wersja polska

[↑ English version](#esphome-rid)

Pasywny detektor dronów dla Home Assistant oparty na **Direct Remote ID**
(ASTM F3411 / ASD-STAN EN 4709-002). Skrzynka zewnętrzna z dwiema płytkami ESP32:

- **Sniffer**: osobny firmware ESP-IDF, który nasłuchuje Remote ID przez
  Wi-Fi beacon, Wi-Fi NAN, BLE 4 legacy i BLE 5 Long Range. Jego radio
  nigdy nie łączy się z żadną siecią.
- **Bridge**: urządzenie ESPHome w Twojej sieci Wi-Fi. Czyta sniffer po UART,
  wystawia encje i zdarzenia do Home Assistant i wgrywa snifferowi nowy
  firmware z release'ów GitHuba przez bootloader ROM ESP32.

> Stan: **wczesny etap.** Sniffer odbiera i dekoduje Remote ID z Wi-Fi beacon,
> Wi-Fi NAN i BLE (legacy, extended, Coded PHY) i wysyła je po UART. Dekodowanie
> jest pokryte testami na hoście, ale nie było jeszcze testowane w terenie
> z prawdziwym dronem. Updater sniffera w bridge'u jest w trakcie pisania.

### Architektura

```
 antena (U.FL)
     │
 ┌───┴──────────────┐  UART0 TX/RX   ┌──────────────────┐   Wi-Fi   ┌────────────────┐
 │ sniffer          │◄──────────────►│ bridge (ESPHome) │◄─────────►│ Home Assistant │
 │ ESP32-S3 / C6    │◄── EN, BOOT ───│ ESP32 / S3       │           └────────────────┘
 │ firmware ESP-IDF │                │ rid_bridge       │── HTTPS ──► release'y GitHub
 └──────────────────┘                └──────────────────┘            (obrazy sniffera)
```

Dlaczego dwie płytki: jedno radio ESP32 nie potrafi jednocześnie przełączać
kanałów w trybie promiscuous i utrzymywać stabilnego połączenia Wi-Fi. Po
podziale radio sniffera służy wyłącznie do nasłuchu.

Dlaczego aktualizacja przez bootloader ROM: sniffer nie potrzebuje hasła do
Wi-Fi ani kodu OTA, a zepsuty firmware sniffera zawsze da się wgrać od nowa
bez otwierania skrzynki.

Sprzęt: sniffer potrzebuje złącza zewnętrznej anteny (ESP32-S3-WROOM-1U albo
Seeed XIAO ESP32-C6). Bridge spokojnie działa na klasycznym ESP32-WROOM-32U.
Szczegóły, połączenia i porady antenowe są w
[docs/hardware.md](docs/hardware.md#wersja-polska); tabela połączeń pin do pinu jest
[tutaj](docs/hardware.md#połączenia-między-płytkami).

### Struktura repozytorium

| Ścieżka | Co to jest |
|---|---|
| `sniffer/` | Projekt ESP-IDF sniffera (targety `esp32s3`, `esp32c6`) |
| `sniffer/components/opendroneid/` | Nakładka na [opendroneid-core-c](https://github.com/opendroneid/opendroneid-core-c) (submoduł git) |
| `sniffer/test_host/` | Testy jednostkowe uruchamiane na hoście |
| `components/rid_bridge/` | Zewnętrzny komponent ESPHome dla bridge'a |
| `custom_components/esphome_rid/` | Integracja Home Assistant: osobny device tracker dla każdego drona |
| `example/` | Przykładowe konfiguracje ESPHome (`esphome-rid-esp32.yaml`, `esphome-rid-s3.yaml`) |
| `docs/hardware.md` | Dobór płytek, połączenia i anteny |
| `docs/protocol.md` | Protokół UART i manifest release'ów |
| `docs/testing.md` | Test na biurku z fałszywym dronem i aplikacją na telefon |
| `tools/rid-test-beacon/` | Nadajnik fałszywego drona do testów (dowolne ESP32) |
| `tools/rid_monitor.py` | Czytelny podgląd wyjścia UART sniffera |
| `tools/make_manifest.py` | Pomocnik do release'ów |

### Użycie komponentu ESPHome

Konfiguracja YAML jest taka sama jak w wersji angielskiej powyżej. Każde
zdarzenie `esphome.rid_drone` zawiera JSON drona (patrz
[docs/protocol.md](docs/protocol.md#wersja-polska)); w automatyzacjach użyj
`{{ trigger.event.data.payload | from_json }}`.

### Home Assistant: osobny tracker dla każdego drona

Bridge wysyła eventy `esphome.rid_drone` (pełna ramka jako JSON w `payload`)
i `esphome.rid_lost` (`key`). Integracja `esphome_rid` z `custom_components/`
zamienia je na osobny `device_tracker.drone_<key>` typu GPS dla każdego
drona, więc każdy dron pojawia się na karcie mapy. Encja znika, gdy bridge
zgłosi utratę drona albo po 120 s bez ramki (do zmiany w opcjach
integracji). Encje nie trafiają do rejestru encji, więc drony, które raz
przeleciały, się nie gromadzą.

Pierwsza ramka nowego drona wywołuje też event `esphome_rid_new_drone`
z polami `key`, `drone_id`, `entity_id`, `latitude`, `longitude`, `rssi`
i `operator_id`. Na nim opieraj powiadomienia.

Instalacja: skopiuj `custom_components/esphome_rid` do
`/config/custom_components/` (albo dodaj to repo do HACS / Marketplace, gdy
będzie publiczne), zrestartuj Home Assistant, potem *Ustawienia → Urządzenia
i usługi → Dodaj integrację → ESPHome RID drones*.

### Budowanie sniffera

```sh
git clone --recursive https://github.com/RadzuPL/esphome-rid
cd esphome-rid/sniffer
idf.py set-target esp32s3   # albo esp32c6
idf.py build flash
# Seeed XIAO ESP32-C6 z zewnętrzną anteną:
# idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.xiao_esp32c6" set-target esp32c6 build flash
```

CI używa ESP-IDF 5.5. Test bez drona opisuje
[docs/testing.md](docs/testing.md#wersja-polska).

### Release'y

Release'y robią się same. Wersja jest w pliku `sniffer/version.txt`. Gdy zmiana
tego pliku trafi do `main`, CI buduje scalone obrazy dla każdego targetu,
tworzy tag `vX.Y.Z` i publikuje
release na GitHubie z plikami `esphome-rid-sniffer-<chip>[-<board>].bin`, obrazami
nadajnika testowego `rid-test-beacon-<chip>.bin`, plikiem `manifest.json` i opisem,
który plik idzie na którą płytkę ([najnowszy release](https://github.com/RadzuPL/esphome-rid/releases/latest)).
Manifest zawiera wersję, rozmiar i SHA-256. Bridge czyta `releases/latest/download/manifest.json`.

### Kwestie prawne

Odbiór rozgłoszeń Remote ID jest pasywny. Nadajnik testowy z `tools/` służy
wyłącznie do krótkich testów na biurku przy małej mocy; zanim cokolwiek
nadasz, sprawdź lokalne przepisy.

### Licencja

Apache License 2.0, patrz [LICENSE](LICENSE) i [NOTICE](NOTICE).
