🇵🇱 [Wersja polska](#wersja-polska)

# Hardware and antennas

The box holds two boards with two different jobs. The sniffer only listens, so
its antenna decides the detection range. The bridge only needs a stable Wi-Fi
link to your network and some RAM for TLS when it fetches a sniffer image.

## Wiring between the boards

Bridge: ESP32-WROOM-32U devkit. Sniffer: ESP32-S3-CAM (recommended start) or
Seeed XIAO ESP32-C6. Labels in `code` are what is usually printed next to the
header pin; your board may print only the number.

> [!WARNING]
> **Do not use the bridge header pins labelled `TX` / `RX` (or `TX0` / `RX0`).**
> On an ESP32 devkit those are UART0 (GPIO1 / GPIO3), wired to the USB chip and
> the log console. The sniffer goes to **GPIO17 `TX2`** and **GPIO16 `RX2`**.
> Wrong pins look exactly like a dead sniffer: `Sniffer online` stays off and
> the bridge log shows nothing. The same trap exists on the sniffer side: if
> unsure which header pin carries the data, hook a USB-UART adapter (RX + GND)
> to it at 115200 and look for a `{"t":"stat",...}` line every 10 s.

| # | Bridge ESP32-WROOM-32U | Signal | Sniffer ESP32-S3-CAM | Sniffer XIAO ESP32-C6 | Notes |
|---|---|---|---|---|---|
| 1 | GPIO17 `TX2` / `17` | UART data, bridge → sniffer | GPIO44 `RX` / `44` | GPIO17 `D7` | TX always goes to RX |
| 2 | GPIO16 `RX2` / `16` | UART data, sniffer → bridge | GPIO43 `TX` / `43` | GPIO16 `D6` | RX always goes to TX |
| 3 | GND `GND` | ground | GND `GND` | GND `GND` | required, even if both boards are on USB |
| 4 | 5V `5V` / `VIN` | 5 V supply | 5V `5V` | 5V `5V` | one 5 V supply for both boards in the box (see below) |
| 5 | GPIO25 `D25` / `25` | EN (reset), bridge → sniffer | EN `RST` / `EN` | EN: RESET button pad | optional on S3 (needed for C6 and remote recovery), via transistor |
| 6 | GPIO26 `D26` / `26` | BOOT, bridge → sniffer | GPIO0 `0`, or the BOOT button pad | GPIO9: BOOT button pad | optional on S3 (needed for C6 and remote recovery), via transistor |

- **First bench test:** lines 1–3 are enough. Power each board from its own
  USB cable and leave line 4 out.
- **In the box:** one 5 V supply into both `5V` pins. Never link the `5V`
  pins while both boards are plugged into USB, because the two USB supplies
  would then fight each other.
- **XIAO ESP32-C6:** use the `esp32c6-xiao` image so the radio uses U.FL.
  EN and GPIO9 are only on the RESET and BOOT buttons, so solder thin wires
  to the button pads on the side that is not tied to GND.
- **S3-CAM:** if `EN` or `0` is not on the header, solder to the RST or BOOT
  button pad in the same way. The camera stays unplugged.
- UART runs at 115200 baud, 8N1, 3.3 V logic on both sides. No level shifter
  is needed.
- **EN and BOOT are optional for an ESP32-S3 sniffer** (firmware 0.1.3+): it
  reboots into its ROM loader on command. Leave them out unless you need them
  for an ESP32-C6 sniffer or for remote recovery of a sniffer whose app does
  not start. If you do wire them, use a transistor:
- **EN and BOOT through a transistor.** Wired straight to
  GPIO25/26, the bridge pins hold the sniffer's EN low whenever the bridge is
  unpowered (through the pin's protection diode), so the sniffer will not boot
  or take a USB flash. Drive each line with a small N-MOSFET, the same trick
  the devkits use for auto-reset: gate to GPIO25 (or 26) through 1 kΩ, 100 kΩ
  gate to GND, source to GND, drain to the sniffer's EN (or IO0). An
  unpowered bridge then leaves both lines alone. 2N7002 or BSS138 work; an
  NPN (BC847, 2N3904) with 4.7 kΩ in the base works too. The transistor
  inverts, so set `inverted: true` on both pins:

  ```yaml
  en_pin:
    number: GPIO25
    inverted: true
  boot_pin:
    number: GPIO26
    inverted: true
  ```

## Sniffer

**Requirement: an external antenna connector (U.FL / IPEX).** All four Remote
ID transports (Wi-Fi beacon, Wi-Fi NAN, BLE 4, BLE 5 Long Range) are 2.4 GHz
and share one antenna, so one good antenna covers everything.

| Board | Verdict |
|---|---|
| ESP32-S3 devkit with **ESP32-S3-WROOM-1U** (U.FL) | Recommended. EN and GPIO0 are on the header pins, so the bridge can reach the ROM bootloader without soldering. |
| **Seeed XIAO ESP32-C6** | Works, compact. Its RF switch must be set to U.FL: use the `esp32c6-xiao` image (Kconfig `RID_XIAO_C6_EXT_ANTENNA`). GPIO9 (BOOT) and EN are not on the header pins, only on the buttons, so you have to solder two wires to the button pads. |
| ESP32-C6 devkit with **ESP32-C6-WROOM-1U** | Works, use the generic `esp32c6` image. |
| Boards with a PCB or ceramic antenna only (S3 supermini, most C3/C6 minis) | Fine on the bench, not on the roof. |

Avoid boards where "external antenna" means moving a 0 Ω resistor next to a
PCB antenna. They work, but the rework is fiddly and easy to get wrong. A
`U` / `1U` module variant is the clean way.

Classic ESP32 is not a sniffer target: it has no BLE 5, so it would miss BLE
Long Range.

## Bridge

**Recommended: classic ESP32 with ESP32-WROOM-32U** (or -32UE) and a U.FL
antenna. It does not need to be new or fast. It reads a UART at 115200 baud,
talks to Home Assistant, and once in a while downloads a sniffer image over
HTTPS. A roof is usually at the edge of Wi-Fi coverage, so an external antenna
helps here too. The example config also sets full TX power and turns off modem
sleep.

Example: [`example/esphome-rid-esp32.yaml`](../example/esphome-rid-esp32.yaml).
An S3 variant is in [`example/esphome-rid-s3.yaml`](../example/esphome-rid-s3.yaml).

**ESP8266 is not supported.** Two reasons:

- Fetching the image from GitHub needs TLS 1.2 plus a redirect to
  `objects.githubusercontent.com`. On ESP8266 that takes most of the ~40 KB of
  free RAM and is unreliable under ESPHome.
- esp-serial-flasher, which flashes the sniffer through its ROM bootloader,
  has ports for ESP32 chips but not for ESP8266.

### Bridge pin choice

The full table is in [Wiring between the boards](#wiring-between-the-boards).

UART0 of the bridge stays on its USB port for logs and the first flash. Keep
the sniffer lines off the strapping pins (GPIO0, 2, 5, 12, 15) and the
input-only pins (GPIO34-39). GPIO16/17 are free on WROOM modules. On WROVER
modules they belong to PSRAM, so pick other pins there.

The EN and BOOT lines will be driven as open-drain outputs (pulled low,
released to the sniffer's own pull-ups). Without them the sniffer can only be
updated over its USB port.

### Limits of a classic ESP32 bridge for the sniffer updater

- **Flash.** A typical 4 MB module holds two ESPHome OTA slots, so there is no
  spare 1 MB to stage a sniffer image (about 0.85 MB merged). The updater
  therefore streams the image straight from GitHub into the sniffer. To keep a
  bad download from erasing a working sniffer, it downloads twice: first to
  check SHA-256 against the manifest, then to flash. A failed flash is still
  recoverable, because the ROM bootloader cannot be overwritten.
- **RAM.** A TLS session needs about 40–50 KB of heap. Do not add
  `esp32_ble_tracker` or `bluetooth_proxy` to the bridge. Wi-Fi and BLE on the
  classic ESP32 share the radio and the RAM, and the sniffer does the listening
  anyway.

An S3 bridge with 8–16 MB flash has neither limit and can stage the image
before touching the sniffer.

## Board notes

### Sniffer on a devkit: shared UART0

On most devkits the sniffer's UART0 (S3: GPIO43 TX, GPIO44 RX) is also wired
to the onboard USB-UART chip (CP2102, CH340, CH343). The bridge connects in
parallel. On many devkits the 5 V header pin feeds the same rail as USB, so
the chip stays powered even with USB unplugged, and its TX output then fights
the bridge on the sniffer's RX line. Typical symptom: the sniffer is online
(sniffer → bridge works) but its firmware version stays unknown, because the
bridge's `info` request never arrives; the sniffer updater fails the same way.
Quick check: press RST on the sniffer while the bridge runs. If the version
appears right after, only the bridge → sniffer direction is broken. Fix:
remove the series resistor between the USB chip's TX output and GPIO44, or
lift that pin.

The same happens, every time, when the pair is powered through the sniffer's
USB port: the USB chip is then active and holds GPIO44. Confirmed on hardware
(2026-12-02): the update from Home Assistant stopped at 25% (image downloaded,
sniffer never entered its ROM loader) while powered from the sniffer's USB,
and went through after moving the power to the bridge's USB. Power the pair
from the bridge side, and plug the sniffer's USB only to flash it by hand.

### ESP32-S3 camera boards as the sniffer

An "ESP32-S3-CAM" board with an ESP32-S3-WROOM-1U-N16R8 module works as a
sniffer. The firmware uses only the radio, UART0, EN and GPIO0. Unplug the
camera ribbon and keep the camera for another project. The camera pins, the
SD slot and the octal PSRAM (GPIO35-37) stay unused.

Wiring: see [Wiring between the boards](#wiring-between-the-boards). The shared-UART0 note above applies here too.

### An ESP32-S3-WROOM-1U on an ESP32-WROOM-32 devkit

This is not an official drop-in. Both U modules measure 18.0 × 19.2 mm, but
the WROOM-32E/UE has 38 pins plus the ground pad and the S3-WROOM-1/1U has 40
plus the ground pad. The extra two are in the bottom row (10 pads vs. 12).
Most pin functions differ. The positions a sniffer needs do line up, though,
according to the pin tables in both datasheets (left column 1-14, right column
from the bottom):

| Position | WROOM-32E/UE | S3-WROOM-1/1U | |
|---|---|---|---|
| left 1, 2, 3 | GND, 3V3, EN | GND, 3V3, EN | same |
| right 1 (bottom) | IO0 | IO0 | same |
| right 10, 11 | RXD0, TXD0 | RXD0, TXD0 | same |
| right 14 (top) | GND | GND | same |
| center pad | GND | GND | same |
| right 2, 3, 4 | IO4, IO16, IO17 | IO35, IO36, IO37 | **octal PSRAM on R8 modules, do not connect** |
| left 13, 14 | IO14, IO12 | IO19, IO20 | native USB D-/D+ |

So the devkit's power, USB-UART and auto-reset keep working with an S3
module, and the bridge wiring from the table above stays the same. The header
labels are wrong for every other pin. Treat the devkit as a carrier for power
and UART only.

Before you reflow anything:

- Lay the S3 module on the bare footprint and check that the side pads line up
  with a caliper or a magnifier. This check is based on the datasheet tables,
  not on a tested board.
- With centered bottom rows, the S3 pins IO46 ... IO48 land on the old pads,
  and IO3 and IO45 hang free. The old bottom-left GND pad then ties IO46 to
  ground. That is harmless: IO46 is pulled down by default, and download mode
  needs it low.
- The ground pad needs hot air or a hot plate. A soldering iron alone will
  not do.

### Stacking the two devkits ("sandwich")

When the bridge devkit and the S3-on-WROOM-32 sniffer devkit are stacked on
header pins, every joined pin ties one bridge GPIO to one sniffer GPIO. With a
WROOM-32 devkit on both sides and these twelve pins joined, the mapping is
(same datasheet tables as above, not checked on a board):

| Header label | Bridge (ESP32) | Sniffer (S3 module) |
|---|---|---|
| IO36, IO39, IO34, IO35 | GPIO36, 39, 34, 35 (input only) | GPIO4, 5, 6, 7 |
| IO32, IO33, IO27 | GPIO32, 33, 27 | GPIO15, 16, 8 |
| IO23, IO22 | GPIO23, 22 | GPIO1, 2 |
| IO21, IO19, IO18 | GPIO21, 19, 18 | GPIO42, 40, 39 |

Nothing needs to move. Neither firmware drives any of these pins: they stay
inputs on both sides, and none of them is a strapping pin on either chip. The
link itself (GPIO17/16, EN on GPIO25, BOOT on GPIO26 on the bridge; RXD0,
TXD0, EN, IO0 on the sniffer) does not use any joined position and still
goes over wires, because the ROM bootloader only talks on UART0.

Rules for later changes:

- Do not use these twelve pins for anything on the bridge (sensors, LEDs). If
  you need one, cut that header pin between the boards first.
- Never join the header positions IO4, IO16 and IO17. On the sniffer side they
  are the octal PSRAM lines (GPIO35-37).

## Antennas

- **Type:** a 2.4 GHz omni dipole, 3–5 dBi. High-gain omnis (8–9 dBi) squash
  the vertical pattern into a flat disc, so a drone close and high above the
  roof falls into the null. Use a directional panel only to cover one sector.
- **Connector:** most Wi-Fi antennas are **RP-SMA**, not SMA. The pigtail must
  match.
- **Cable:** thin U.FL pigtails (1.13 mm) lose roughly 1 dB per 30 cm at
  2.4 GHz. Keep them short and put the antenna on a bulkhead connector on the
  box. U.FL connectors are rated for only about 30 mating cycles.
- **Placement:** vertical, above the roof edge, clear of metal (gutters,
  flashing, satellite dishes).
- **Two antennas in one box:** keep the bridge antenna at least 30 cm from the
  sniffer antenna. The bridge transmits on your access point's channel, and a
  strong signal next to the sniffer desensitises its receiver on nearby
  channels. If your AP is on 1, 6 or 11, it overlaps the sniffer's channel plan.
- **Enclosure:** use a plastic box. Metal blocks the signal.

---

## Wersja polska

[↑ English version](#hardware-and-antennas)

W skrzynce są dwie płytki o różnych zadaniach. Sniffer tylko słucha, więc
zasięg wykrywania zależy od jego anteny. Bridge potrzebuje stabilnego Wi-Fi do
Twojej sieci i trochę RAM-u na TLS, kiedy pobiera obraz dla sniffera.

### Połączenia między płytkami

Bridge: devkit ESP32-WROOM-32U. Sniffer: ESP32-S3-CAM (zalecany na start)
albo Seeed XIAO ESP32-C6. Napisy w `code` to opisy, które zwykle są
nadrukowane przy goldpinie; Twoja płytka może mieć tylko sam numer.

> [!WARNING]
> **Nie używaj pinów bridge'a opisanych `TX` / `RX` (albo `TX0` / `RX0`).**
> Na devkicie ESP32 to UART0 (GPIO1 / GPIO3), podpięty do układu USB i konsoli
> logów. Sniffer idzie do **GPIO17 `TX2`** i **GPIO16 `RX2`**. Złe piny
> wyglądają dokładnie jak martwy sniffer: `Sniffer online` zostaje wyłączony,
> a w logach bridge'a nic nie ma. Ta sama pułapka jest po stronie sniffera:
> jeśli nie wiesz, którym pinem idą dane, podepnij adapter USB-UART (RX + GND)
> na 115200 i szukaj linii `{"t":"stat",...}` co 10 s.

| # | Bridge ESP32-WROOM-32U | Sygnał | Sniffer ESP32-S3-CAM | Sniffer XIAO ESP32-C6 | Uwagi |
|---|---|---|---|---|---|
| 1 | GPIO17 `TX2` / `17` | dane UART, bridge → sniffer | GPIO44 `RX` / `44` | GPIO17 `D7` | TX zawsze do RX |
| 2 | GPIO16 `RX2` / `16` | dane UART, sniffer → bridge | GPIO43 `TX` / `43` | GPIO16 `D6` | RX zawsze do TX |
| 3 | GND `GND` | masa | GND `GND` | GND `GND` | konieczna, nawet gdy obie płytki są na USB |
| 4 | 5V `5V` / `VIN` | zasilanie 5 V | 5V `5V` | 5V `5V` | jeden zasilacz 5 V dla obu płytek w skrzynce (niżej) |
| 5 | GPIO25 `D25` / `25` | EN (reset), bridge → sniffer | EN `RST` / `EN` | EN: pad przycisku RESET | opcjonalne dla S3 (potrzebne dla C6 i zdalnego ratunku), przez tranzystor |
| 6 | GPIO26 `D26` / `26` | BOOT, bridge → sniffer | GPIO0 `0` albo pad przycisku BOOT | GPIO9: pad przycisku BOOT | opcjonalne dla S3 (potrzebne dla C6 i zdalnego ratunku), przez tranzystor |

- **Pierwszy test na biurku:** wystarczą linie 1–3. Każdą płytkę zasil z jej
  własnego kabla USB, a linię 4 pomiń.
- **W skrzynce:** jeden zasilacz 5 V do obu pinów `5V`. Nigdy nie łącz pinów
  `5V`, gdy obie płytki są wpięte w USB, bo wtedy dwa zasilania USB walczą
  ze sobą.
- **XIAO ESP32-C6:** użyj obrazu `esp32c6-xiao`, żeby radio korzystało
  z U.FL. EN i GPIO9 są tylko na przyciskach RESET i BOOT, więc przylutuj
  cienkie przewody do tych padów przycisków, które nie są połączone z GND.
- **S3-CAM:** jeśli `EN` albo `0` nie wychodzi na goldpin, przylutuj się tak
  samo do padu przycisku RST albo BOOT. Kamera zostaje odpięta.
- UART: 115200 bodów, 8N1, logika 3,3 V po obu stronach. Konwerter poziomów
  nie jest potrzebny.
- **EN i BOOT są opcjonalne dla sniffera ESP32-S3** (firmware 0.1.3+): sam
  restartuje się do bootloadera ROM na polecenie. Pomiń je, chyba że masz
  sniffer ESP32-C6 albo chcesz zdalnie ratować sniffer, którego aplikacja nie
  startuje. Jeśli je podłączasz, to przez tranzystor:
- **EN i BOOT przez tranzystor.** Przy połączeniu wprost z
  GPIO25/26 piny bridge'a trzymają EN sniffera w stanie niskim, gdy bridge
  nie ma zasilania (przez diodę zabezpieczającą pinu). Sniffer wtedy nie
  wystartuje i nie da się go wgrać po USB. Steruj każdą linią małym
  N-MOSFET-em, tak jak robi to auto-reset na devkitach: bramka do GPIO25
  (albo 26) przez 1 kΩ, 100 kΩ z bramki do GND, źródło do GND, dren do EN
  (albo IO0) sniffera. Bridge bez zasilania zostawia wtedy obie linie
  w spokoju. Pasuje 2N7002 albo BSS138; NPN (BC847, 2N3904) z 4,7 kΩ w bazie
  też zadziała. Tranzystor odwraca logikę, więc ustaw `inverted: true` na obu
  pinach:

  ```yaml
  en_pin:
    number: GPIO25
    inverted: true
  boot_pin:
    number: GPIO26
    inverted: true
  ```

### Sniffer

**Wymóg: złącze zewnętrznej anteny (U.FL / IPEX).** Wszystkie cztery kanały
Remote ID (Wi-Fi beacon, Wi-Fi NAN, BLE 4, BLE 5 Long Range) działają na
2,4 GHz i dzielą jedną antenę. Jedna dobra antena obsłuży wszystko.

| Płytka | Ocena |
|---|---|
| Devkit ESP32-S3 z modułem **ESP32-S3-WROOM-1U** (U.FL) | Zalecana. EN i GPIO0 są na goldpinach, więc bridge dostanie się do bootloadera ROM bez lutowania. |
| **Seeed XIAO ESP32-C6** | Działa, jest mała. Przełącznik RF trzeba ustawić na U.FL: użyj obrazu `esp32c6-xiao` (Kconfig `RID_XIAO_C6_EXT_ANTENNA`). GPIO9 (BOOT) i EN nie są wyprowadzone na piny, tylko na przyciski, więc trzeba dolutować dwa przewody do padów przycisków. |
| Devkit ESP32-C6 z modułem **ESP32-C6-WROOM-1U** | Działa, użyj zwykłego obrazu `esp32c6`. |
| Płytki tylko z anteną PCB albo ceramiczną (S3 supermini, większość małych C3/C6) | Dobre na biurko, nie na dach. |

Omijaj płytki, na których „zewnętrzna antena” oznacza przelutowanie rezystora
0 Ω obok anteny PCB. Da się, ale to dłubanina i łatwo coś zepsuć. Czysta
droga to moduł w wersji `U` / `1U`.

Klasyczne ESP32 nie nadaje się na sniffer: nie ma BLE 5, więc nie złapie
BLE Long Range.

### Bridge

**Zalecany: klasyczne ESP32 z modułem ESP32-WROOM-32U** (albo -32UE) i
anteną na U.FL. Nie musi być nowe ani szybkie. Czyta UART z prędkością 115200,
rozmawia z Home Assistant i od czasu do czasu pobiera obraz sniffera po HTTPS.
Dach zwykle jest na skraju zasięgu Wi-Fi, więc zewnętrzna antena pomaga i tutaj.
Przykładowa konfiguracja ustawia też pełną moc nadawania i wyłącza modem sleep.

Przykład: [`example/esphome-rid-esp32.yaml`](../example/esphome-rid-esp32.yaml).
Wariant dla S3: [`example/esphome-rid-s3.yaml`](../example/esphome-rid-s3.yaml).

**ESP8266 nie jest obsługiwane.** Z dwóch powodów:

- Pobranie obrazu z GitHuba wymaga TLS 1.2 i przekierowania na
  `objects.githubusercontent.com`. Na ESP8266 zjada to większość z ~40 KB
  wolnego RAM-u i w ESPHome działa zawodnie.
- esp-serial-flasher, który wgrywa sniffer przez jego bootloader ROM, ma porty
  dla układów ESP32, ale nie dla ESP8266.

#### Wybór pinów bridge'a

Pełna tabela jest w sekcji [Połączenia między płytkami](#połączenia-między-płytkami).

UART0 bridge'a zostaje na USB do logów i pierwszego wgrania. Linii do sniffera
nie podłączaj do pinów strapping (GPIO0, 2, 5, 12, 15) ani do pinów tylko
wejściowych (GPIO34-39). GPIO16/17 są wolne na modułach WROOM. Na modułach
WROVER zajmuje je PSRAM, więc tam wybierz inne piny.

Linie EN i BOOT będą sterowane jako wyjścia open-drain (ściągane w dół,
zwalniane do pull-upów sniffera). Bez nich sniffer da się aktualizować tylko
przez jego port USB.

#### Ograniczenia klasycznego ESP32 dla updatera sniffera

- **Flash.** Typowy moduł 4 MB mieści dwa sloty OTA ESPHome, więc nie zostaje
  wolny 1 MB na przechowanie obrazu sniffera (scalony ma około 0,85 MB). Dlatego
  updater przesyła obraz strumieniem z GitHuba prosto do sniffera. Żeby
  uszkodzone pobranie nie skasowało działającego sniffera, pobiera obraz dwa
  razy: najpierw sprawdza SHA-256 z manifestem, potem wgrywa. Nieudane wgranie
  i tak da się naprawić, bo bootloadera ROM nie da się nadpisać.
- **RAM.** Sesja TLS potrzebuje około 40–50 KB sterty. Nie dodawaj do bridge'a
  `esp32_ble_tracker` ani `bluetooth_proxy`. Na klasycznym ESP32 Wi-Fi i BLE
  dzielą radio i RAM, a nasłuchem i tak zajmuje się sniffer.

Bridge na S3 z flashem 8–16 MB nie ma żadnego z tych ograniczeń i może
przechować obraz, zanim dotknie sniffera.

### Uwagi o płytkach

#### Sniffer na devkicie: wspólny UART0

Na większości devkitów UART0 sniffera (S3: GPIO43 TX, GPIO44 RX) jest też
podłączony do układu USB-UART na płytce (CP2102, CH340, CH343). Bridge wpina
się równolegle. Na wielu devkitach pin 5 V z goldpinów zasila tę samą szynę co
USB, więc układ ma zasilanie także bez kabla USB, a jego wyjście TX walczy
z bridge'em na linii RX sniffera. Typowy objaw: sniffer jest online (kierunek
sniffer → bridge działa), ale wersja firmware zostaje nieznana, bo zapytanie
`info` z bridge'a nie dochodzi; updater sniffera pada z tego samego powodu.
Szybki test: naciśnij RST na snifferze przy działającym bridge'u. Jeśli wersja
zaraz się pojawi, zepsuty jest tylko kierunek bridge → sniffer. Naprawa:
wylutuj rezystor szeregowy między wyjściem TX układu USB a GPIO44 albo podnieś
tę nóżkę.

To samo dzieje się zawsze, gdy zestaw jest zasilany przez USB sniffera: układ
USB jest wtedy aktywny i trzyma GPIO44. Potwierdzone na sprzęcie (2026-12-02):
aktualizacja z Home Assistant stawała na 25% (obraz pobrany, sniffer nie
wchodził w bootloader ROM) przy zasilaniu z USB sniffera i przeszła po
przepięciu zasilania na USB bridge'a. Zasilaj zestaw od strony bridge'a,
a USB sniffera podłączaj tylko do ręcznego flashowania.

#### Płytki ESP32-S3 z kamerą jako sniffer

Płytka „ESP32-S3-CAM” z modułem ESP32-S3-WROOM-1U-N16R8 nadaje się na
sniffer. Firmware używa tylko radia, UART0, EN i GPIO0. Odepnij taśmę kamery
i odłóż kamerę na inny projekt. Piny kamery, slot SD i PSRAM octal (GPIO35-37)
zostają nieużywane.

Połączenia: patrz [Połączenia między płytkami](#połączenia-między-płytkami). Uwaga o wspólnym UART0 powyżej dotyczy też tej płytki.

#### ESP32-S3-WROOM-1U na devkicie od ESP32-WROOM-32

To nie jest oficjalny zamiennik. Oba moduły U mają 18,0 × 19,2 mm, ale
WROOM-32E/UE ma 38 pinów plus pad masy, a S3-WROOM-1/1U ma 40 plus pad masy.
Dwa dodatkowe są w dolnym rzędzie (10 padów zamiast 12). Większość funkcji
pinów jest inna. Według tabel pinów z obu datasheetów pokrywają się jednak
dokładnie te pozycje, których potrzebuje sniffer (lewa kolumna 1-14, prawa
kolumna liczona od dołu):

| Pozycja | WROOM-32E/UE | S3-WROOM-1/1U | |
|---|---|---|---|
| lewa 1, 2, 3 | GND, 3V3, EN | GND, 3V3, EN | to samo |
| prawa 1 (dół) | IO0 | IO0 | to samo |
| prawa 10, 11 | RXD0, TXD0 | RXD0, TXD0 | to samo |
| prawa 14 (góra) | GND | GND | to samo |
| pad środkowy | GND | GND | to samo |
| prawa 2, 3, 4 | IO4, IO16, IO17 | IO35, IO36, IO37 | **PSRAM octal w modułach R8, nic nie podłączać** |
| lewa 13, 14 | IO14, IO12 | IO19, IO20 | natywne USB D-/D+ |

Zasilanie, USB-UART i auto-reset devkita działają więc dalej z modułem S3,
a połączenia z bridge'em z tabeli powyżej się nie zmieniają. Opisy pozostałych
goldpinów są błędne. Traktuj devkit wyłącznie jako nośnik zasilania i UART.

Zanim cokolwiek przelutujesz:

- Połóż moduł S3 na gołym footprincie i sprawdź suwmiarką albo pod lupą, czy
  boczne pady się pokrywają. Ta analiza wynika z tabel w datasheetach, a nie
  z przetestowanej płytki.
- Przy wyśrodkowanych dolnych rzędach piny S3 od IO46 do IO48 trafiają na stare
  pady, a IO3 i IO45 zostają w powietrzu. Stary dolny lewy pad GND zwiera wtedy
  IO46 do masy. To nieszkodliwe: IO46 domyślnie jest ściągnięty w dół, a tryb
  download i tak wymaga stanu niskiego.
- Pad masy wymaga hot aira albo płyty grzewczej. Sama lutownica nie wystarczy.

#### Dwa devkity na kanapkę

Gdy devkit bridge'a i devkit sniffera (S3 na płytce od WROOM-32) są złożone na
goldpinach, każdy wspólny pin łączy jeden GPIO bridge'a z jednym GPIO sniffera.
Przy devkicie WROOM-32 po obu stronach i tych dwunastu połączonych pinach
wygląda to tak (te same tabele z datasheetów co wyżej, bez sprawdzenia na
płytce):

| Opis na goldpinie | Bridge (ESP32) | Sniffer (moduł S3) |
|---|---|---|
| IO36, IO39, IO34, IO35 | GPIO36, 39, 34, 35 (tylko wejścia) | GPIO4, 5, 6, 7 |
| IO32, IO33, IO27 | GPIO32, 33, 27 | GPIO15, 16, 8 |
| IO23, IO22 | GPIO23, 22 | GPIO1, 2 |
| IO21, IO19, IO18 | GPIO21, 19, 18 | GPIO42, 40, 39 |

Niczego nie trzeba przenosić. Żaden z firmware'ów nie steruje tymi pinami:
po obu stronach zostają wejściami i żaden nie jest pinem strapping na żadnym
z układów. Samo łącze (po stronie bridge'a GPIO17/16, EN na GPIO25, BOOT na
GPIO26; po stronie sniffera RXD0, TXD0, EN, IO0) nie korzysta z żadnej wspólnej
pozycji i dalej idzie przewodami, bo bootloader ROM rozmawia tylko po UART0.

Zasady na przyszłość:

- Nie używaj tych dwunastu pinów na bridge'u do niczego (czujniki, LED-y).
  Jeśli któryś jest potrzebny, najpierw przetnij ten goldpin między płytkami.
- Nigdy nie łącz pozycji IO4, IO16 i IO17. Po stronie sniffera to linie
  PSRAM octal (GPIO35-37).

### Anteny

- **Typ:** dookólny dipol 2,4 GHz, 3–5 dBi. Dookólne anteny o dużym zysku
  (8–9 dBi) spłaszczają charakterystykę pionową w dysk, więc dron blisko i
  wysoko nad dachem wpada w minimum. Antenę kierunkową (panel) stosuj tylko
  do pokrycia jednego sektora.
- **Złącze:** większość anten Wi-Fi ma **RP-SMA**, nie SMA. Pigtail musi
  pasować.
- **Kabel:** cienkie pigtaile U.FL (1,13 mm) tracą mniej więcej 1 dB na 30 cm
  przy 2,4 GHz. Trzymaj je krótko i montuj antenę na przepuście w ściance
  skrzynki. Złącza U.FL wytrzymują tylko około 30 cykli wpięcia.
- **Montaż:** pionowo, ponad krawędzią dachu, z dala od metalu (rynny,
  obróbki blacharskie, talerze satelitarne).
- **Dwie anteny w jednej skrzynce:** antena bridge'a co najmniej 30 cm od anteny
  sniffera. Bridge nadaje na kanale Twojego access pointa, a silny sygnał tuż
  obok sniffera ogłusza jego odbiornik na sąsiednich kanałach. Jeśli AP stoi na
  kanale 1, 6 albo 11, nakłada się na plan kanałów sniffera.
- **Obudowa:** plastikowa skrzynka. Metal blokuje sygnał.
