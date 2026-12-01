🇵🇱 [Wersja polska poniżej](#wersja-polska)

## esphome-rid __VERSION__

Passive Remote ID drone detector for Home Assistant: sniffer firmware, a bench
test transmitter and the release manifest for the bridge.

### Which file goes where

All `.bin` files are **merged images: flash them at offset `0x0`**. The
easiest way is the browser, with no install:
[esptool-js](https://espressif.github.io/esptool-js/) (Chrome/Edge) →
*Connect* → *Erase Flash* → *Flash Address* `0x0` → *Program* → press RST.

| File | Board | Purpose |
|---|---|---|
| `esphome-rid-sniffer-esp32s3-__VERSION__.bin` | any ESP32-S3 (ESP32-S3-CAM, S3 devkit with WROOM-1U) | sniffer |
| `esphome-rid-sniffer-esp32c6-__VERSION__.bin` | ESP32-C6 devkit (e.g. C6-WROOM-1U) | sniffer |
| `esphome-rid-sniffer-esp32c6-xiao-__VERSION__.bin` | Seeed XIAO ESP32-C6 | sniffer, RF switch set to the U.FL antenna |
| `rid-test-beacon-<chip>-__VERSION__.bin` (esp32c3, esp32s3, esp32c6) | spare board | **fake drone for desk tests only**, all four transports |
| `rid-test-beacon-esp32-__VERSION__.bin` | classic ESP32 | fake drone, without BLE Long Range |
| `manifest.json` | – | read by the bridge's sniffer updater (version, size, SHA-256) |

The **bridge** has no binary here. ESPHome builds it from YAML: see
[`example/`](__TREE__/example) and the
[wiring table](__TREE__/docs/hardware.md#wiring-between-the-boards).

The test beacon image flies its circle around position 0/0. Build it yourself
(`tools/rid-test-beacon`, `idf.py menuconfig`) to move it near you. It is a
fake, low-power transmitter: keep it on the desk and switch it off after the test.

Docs: [bench test](__TREE__/docs/testing.md) ·
[hardware and antennas](__TREE__/docs/hardware.md) ·
[UART protocol](__TREE__/docs/protocol.md)

---

## Wersja polska

### Który plik na którą płytkę

Wszystkie pliki `.bin` to **scalone obrazy: wgrywasz je pod offset `0x0`**.
Najprościej w przeglądarce, bez instalowania czegokolwiek:
[esptool-js](https://espressif.github.io/esptool-js/) (Chrome/Edge) →
*Connect* → *Erase Flash* → *Flash Address* `0x0` → *Program* → RST.

| Plik | Płytka | Do czego |
|---|---|---|
| `esphome-rid-sniffer-esp32s3-__VERSION__.bin` | dowolne ESP32-S3 (ESP32-S3-CAM, devkit S3 z WROOM-1U) | sniffer |
| `esphome-rid-sniffer-esp32c6-__VERSION__.bin` | devkit ESP32-C6 (np. C6-WROOM-1U) | sniffer |
| `esphome-rid-sniffer-esp32c6-xiao-__VERSION__.bin` | Seeed XIAO ESP32-C6 | sniffer, przełącznik RF ustawiony na antenę U.FL |
| `rid-test-beacon-<chip>-__VERSION__.bin` (esp32c3, esp32s3, esp32c6) | zapasowa płytka | **fałszywy dron tylko do testów na biurku**, wszystkie cztery transporty |
| `rid-test-beacon-esp32-__VERSION__.bin` | klasyczne ESP32 | fałszywy dron, bez BLE Long Range |
| `manifest.json` | – | czyta go updater sniffera w bridge'u (wersja, rozmiar, SHA-256) |

**Bridge** nie ma tu pliku. ESPHome buduje go z YAML: patrz
[`example/`](__TREE__/example) i
[tabela połączeń](__TREE__/docs/hardware.md#połączenia-między-płytkami).

Obraz nadajnika testowego lata kółkiem wokół pozycji 0/0. Żeby przenieść go
w okolicę, zbuduj go sam (`tools/rid-test-beacon`, `idf.py menuconfig`). To
fałszywy nadajnik małej mocy: trzymaj go na biurku i wyłącz po teście.

Dokumentacja: [test na biurku](__TREE__/docs/testing.md#wersja-polska) ·
[sprzęt i anteny](__TREE__/docs/hardware.md#wersja-polska) ·
[protokół UART](__TREE__/docs/protocol.md#wersja-polska)

### Changes / Zmiany
