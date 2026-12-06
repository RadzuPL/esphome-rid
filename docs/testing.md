🇵🇱 [Wersja polska](#wersja-polska)

# Bench testing

The sniffer can be tested on the desk with any **Remote ID source**: a drone
that broadcasts Direct Remote ID, or a Remote ID test transmitter. A phone app
tells you whether the source itself works before you blame the sniffer.

> **Test transmitters stay on the desk.** If you use one, keep its power low,
> give it an obviously fake ID and switch it off after the test: fake Remote ID
> broadcasts can confuse other receivers, including those of the authorities.

## What you need

| Item | Notes |
|---|---|
| Remote ID source | A drone that broadcasts Remote ID, or a test transmitter. The `ble_lr` counter only moves with a source that transmits BLE 5 Long Range. |
| Sniffer board | ESP32-S3 or ESP32-C6 with the sniffer firmware. |
| USB-UART adapter (3.3 V) | Only if the sniffer board has no USB-UART chip on UART0 (for example the S3 SuperMini, which only has native USB). |
| Phone | Android with **OpenDroneID OSM** or **Drone Scanner** (Dronetag); Drone Scanner also exists for iOS. |
| ESP-IDF 5.5 | Or download the build artifacts from the GitHub Actions run. |

Phone limitations worth knowing: iOS receives only Bluetooth Remote ID. On
Android, Wi-Fi NAN and BLE Long Range work only if the phone's chipset supports
them (the OSM app shows this), and Android throttles Wi-Fi scans, so beacon
updates on the phone arrive every few seconds at best.

## 0. Flashing order with both boards on the desk

Order: **Remote ID source checked with the phone → sniffer → bridge.** Each
step has its own check, so a fault shows up where it starts.

**Wiring while flashing.** Keep both boards on their own USB cables and never
connect the `5V` line ([hardware.md](hardware.md#wiring-between-the-boards),
line 4). Leave GND connected. A board without power must not have signal wires
to a powered one: its pins clamp the lines through their protection diodes and
can hold the other board in reset. Disconnect line 1 (bridge TX → sniffer RX)
whenever you flash or monitor the sniffer through its USB-UART (`COM`/`UART`)
port, because two outputs then drive the same pin.

**Images.** Download them from
[Releases](https://github.com/RadzuPL/esphome-rid/releases/latest): the release
notes say which file goes on which board. The images are merged (bootloader,
partition table, app), so they always go to offset **0x0**. Builds of unreleased commits on `main` are under GitHub →
Actions → *sniffer* → *Artifacts* (one ZIP per image).

**Flashing in the browser (recommended).** No install needed. Use Chrome or
Edge (Web Serial) and open <https://espressif.github.io/esptool-js/>:

1. Baud rate 921600 (lower it to 115200 if flashing fails), then **Connect**
   and pick the board's port.
2. On a board that ran other firmware before, click **Erase Flash**.
3. Under *Program*, set *Flash Address* to `0x0`, choose the `.bin` and click
   **Program**.
4. Press **RST** on the board.

[ESPHome Web](https://web.esphome.io/) also works: *Connect → Install* and
pick the `.bin`. It writes the file at 0x0 as well.

**Watching the sniffer without a terminal.** Use the *Console* tab of the same
esptool-js page at **115200** baud, on the sniffer's **UART/COM** port (UART0).
The native USB port shows only the boot log. Each line is plain JSON followed
by a CRC, for example:

```
{"t":"stat","s":7,"up":60,"drones":1,"rx":{"wifi_beacon":42,"wifi_nan":118,"ble_legacy":230,"ble_lr":51},"heap":181234}*F633
```

Look for `"t":"hello"` after a reset, a `stat` line every 10 s and `drone`
lines with the ID of your Remote ID source. `tools/rid_monitor.py` shows the
same data in a nicer form if you do want a terminal. Disconnect the console
before you flash again, because only one program can hold the port.

**Flashing from the command line (alternative).**

```sh
gh release download -R RadzuPL/esphome-rid -p "esphome-rid-sniffer-esp32s3-v*.bin"
pip install esptool
python -m esptool --chip esp32s3 -p <port> erase_flash
python -m esptool --chip esp32s3 -p <port> write_flash 0x0 esphome-rid-sniffer-esp32s3-v<version>.bin
```

`python -m esptool` with `erase_flash` / `write_flash` works on esptool 4.x
and 5.x.

**Download mode by hand.** Use this if the flasher cannot connect (`No serial data received`,
`Failed to connect`): hold **BOOT**, press and release **RST**, then release
**BOOT**. After flashing over native USB, press **RST** once more, because the
chip may stay in download mode.

**Bridge.** The repository is private for now, so ESPHome cannot fetch
`github://RadzuPL/esphome-rid`. Copy `components/rid_bridge` into
`/config/esphome/components/rid_bridge` on Home Assistant and use:

```yaml
external_components:
  - source:
      type: local
      path: components
    components: [rid_bridge]
```
The first flash of the bridge goes
over USB: in the ESPHome dashboard use *Install → Plug into this computer*, or
use *Manual download* and write the factory image with esptool at 0x0. Later
updates go over the air.

The bridge publishes the sniffer's firmware version from `hello`, which the
sniffer sends only at boot. If *Sniffer firmware* stays unknown, press **RST**
on the sniffer once the bridge is online.

## 1. Check the Remote ID source with the phone

Open OpenDroneID OSM or Drone Scanner next to the source. Within a few seconds
it should show the source's ID and position. If the phone sees nothing, fix
the source first (power, Remote ID enabled, BLE permission of the app); the
sniffer will not see it either.

This is also the quickest way to check a real drone: **if the phone app does
not show your drone, it is not broadcasting Remote ID**. Small C0-class drones
such as the DJI Neo most likely do not broadcast it at all.

## 2. Flash the sniffer and watch its output

```sh
cd sniffer
idf.py set-target esp32s3        # or esp32c6
idf.py build flash
```

The sniffer talks on **UART0**, not on the USB console:

- Dev boards with a USB-UART chip (e.g. ESP32-S3-DevKitC-1): use the port
  labelled **UART**.
- S3 SuperMini and other native-USB-only boards: connect a 3.3 V USB-UART
  adapter to U0TXD/U0RXD (GPIO43/GPIO44 on the S3, GPIO16/GPIO17 on the C6)
  and GND.

Then:

```sh
pip install pyserial
python3 tools/rid_monitor.py /dev/ttyUSB0
```

Expected output:

```
12:00:01 HELLO fw=0.1.0 chip=esp32s3 reset=poweron proto=1
12:00:02 DRONE TEST-DRONE-01          wifi_nan    rssi=-38 ch=6 52.123... h=30.0m op=TEST-OPERATOR
12:00:11 stat  up=10s drones=1 wifi_beacon=14 wifi_nan=15 ble_legacy=38 ble_lr=9 heap=180000
```

## 3. Pass criteria

| Check | Pass |
|---|---|
| `hello` after reset | appears once, `fw` matches the build |
| `stat` every 10 s | yes |
| `rx.wifi_nan` | grows while a Wi-Fi NAN source transmits |
| `rx.wifi_beacon` | grows (slower: the sniffer is on channel 6 only part of the time) |
| `rx.ble_legacy` | grows |
| `rx.ble_lr` | grows if the source transmits BLE 5 Long Range, otherwise stays 0 |
| `drone` frame | `id`, `lat`/`lon`, `h`, `op_id` present; position moves |
| Source switched off | `lost` frame for its key after about 60 s |
| `bad CRC` lines | none, apart from right after a reset |

To see which transport delivered a frame, look at `src`. The tracker reports the
transport of the most recent frame, so `src` changes as different transports
arrive.

## 4. Bridge and Home Assistant

Once the bridge firmware is on the second board (see the README), the same test
should produce `esphome.rid_drone` events in Home Assistant (Developer tools →
Events → listen to `esphome.rid_drone`) and a `Drones in range` value of 1.

## Troubleshooting

| Symptom | Likely cause |
|---|---|
| Phone sees the source, sniffer counters stay 0 | wrong UART pins or port; sniffer not running (no `hello`) |
| Only `bad CRC` lines | wrong baud rate (must be 115200) |
| `wifi_*` counters 0, BLE fine | source transmits BLE only, or Wi-Fi on a channel other than 6 |
| `ble_lr` always 0 | source has no BLE 5 Long Range, or sniffer is not S3/C6 |
| Drone never times out | the source is still running somewhere |

---

## Wersja polska

[↑ English version](#bench-testing)

# Test na biurku

Sniffer można przetestować na biurku z dowolnym **źródłem Remote ID**: dronem,
który nadaje Direct Remote ID, albo testowym nadajnikiem Remote ID. Aplikacja
na telefonie pokaże, czy samo źródło działa, zanim zaczniesz szukać błędu
w snifferze.

> **Nadajnik testowy zostaje na biurku.** Jeśli go używasz, trzymaj niską moc,
> daj mu jawnie fałszywe ID i wyłącz po teście: fałszywe rozgłoszenia Remote ID
> mogą mylić inne odbiorniki, także te należące do służb.

## Co jest potrzebne

| Element | Uwagi |
|---|---|
| Źródło Remote ID | Dron, który nadaje Remote ID, albo nadajnik testowy. Licznik `ble_lr` rośnie tylko przy źródle nadającym BLE 5 Long Range. |
| Płytka sniffera | ESP32-S3 lub ESP32-C6 z firmware'em sniffera. |
| Przejściówka USB-UART (3,3 V) | Tylko gdy płytka sniffera nie ma układu USB-UART na UART0 (np. S3 SuperMini, który ma tylko natywne USB). |
| Telefon | Android z **OpenDroneID OSM** albo **Drone Scanner** (Dronetag); Drone Scanner jest też na iOS. |
| ESP-IDF 5.5 | Albo pobierz gotowe pliki z przebiegu GitHub Actions. |

Ograniczenia telefonów: iOS odbiera tylko Remote ID po Bluetooth. Na Androidzie
Wi-Fi NAN i BLE Long Range działają tylko wtedy, gdy obsługuje je chipset
telefonu (aplikacja OSM to pokazuje), a Android ogranicza skanowanie Wi-Fi, więc
aktualizacje beaconów przychodzą na telefon w najlepszym razie co kilka sekund.

## 0. Kolejność wgrywania, gdy obie płytki leżą na biurku

Kolejność: **źródło Remote ID sprawdzone telefonem → sniffer → bridge.** Każdy krok ma własne
sprawdzenie, więc usterka wychodzi tam, gdzie powstaje.

**Połączenia na czas wgrywania.** Każda płytka na własnym kablu USB. Linii
`5V` nie łącz nigdy ([hardware.md](hardware.md#połączenia-między-płytkami),
linia 4). GND zostaw podłączone. Płytka bez zasilania nie może mieć przewodów
sygnałowych do zasilonej: jej piny obcinają linie przez diody zabezpieczające
i mogą trzymać drugą płytkę w resecie. Odepnij linię 1 (TX bridge'a → RX
sniffera) za każdym razem, gdy wgrywasz albo podglądasz sniffer przez jego port
USB-UART (`COM`/`UART`), bo wtedy dwa wyjścia sterują tym samym pinem.

**Obrazy.** Pobierz je z
[Releases](https://github.com/RadzuPL/esphome-rid/releases/latest): opis
release'u mówi, który plik idzie na którą płytkę. Obrazy są scalone
(bootloader, tablica partycji, aplikacja), więc zawsze idą pod offset **0x0**.
Buildy niewydanych commitów
z `main` są w GitHub → Actions → *sniffer* → *Artifacts* (jeden ZIP na obraz).

**Wgrywanie w przeglądarce (zalecane).** Nic nie trzeba instalować. Użyj
Chrome albo Edge (Web Serial) i otwórz <https://espressif.github.io/esptool-js/>:

1. Baud rate 921600 (jeśli wgrywanie się sypie, zejdź do 115200), potem
   **Connect** i wybierz port płytki.
2. Na płytce, która miała wcześniej inny firmware, kliknij **Erase Flash**.
3. W sekcji *Program* ustaw *Flash Address* na `0x0`, wybierz plik `.bin`
   i kliknij **Program**.
4. Naciśnij **RST** na płytce.

Działa też [ESPHome Web](https://web.esphome.io/): *Connect → Install* i wybór
pliku `.bin`. Również zapisuje go pod 0x0.

**Podgląd sniffera bez terminala.** Użyj zakładki *Console* na tej samej
stronie esptool-js, z prędkością **115200**, na porcie **UART/COM** sniffera
(UART0). Natywny port USB pokazuje tylko log startowy. Każda linia to zwykły
JSON z sumą CRC na końcu, na przykład:

```
{"t":"stat","s":7,"up":60,"drones":1,"rx":{"wifi_beacon":42,"wifi_nan":118,"ble_legacy":230,"ble_lr":51},"heap":181234}*F633
```

Szukaj `"t":"hello"` po resecie, linii `stat` co 10 s i linii `drone`
z ID Twojego źródła Remote ID. Jeśli jednak chcesz terminal,
`tools/rid_monitor.py` pokazuje te same dane czytelniej. Przed ponownym
wgrywaniem rozłącz konsolę, bo port może trzymać tylko jeden program.

**Wgrywanie z linii poleceń (alternatywa).**

```sh
gh release download -R RadzuPL/esphome-rid -p "esphome-rid-sniffer-esp32s3-v*.bin"
pip install esptool
python -m esptool --chip esp32s3 -p <port> erase_flash
python -m esptool --chip esp32s3 -p <port> write_flash 0x0 esphome-rid-sniffer-esp32s3-v<version>.bin
```

`python -m esptool` z `erase_flash` / `write_flash` działa w esptool 4.x
i 5.x.

**Ręczne wejście w tryb download.** Użyj, gdy esptool zgłasza
`No serial data received` albo `Failed to connect`: trzymaj **BOOT**, naciśnij
i puść **RST**, potem puść **BOOT**. Po wgraniu przez natywne USB naciśnij
jeszcze raz **RST**, bo układ potrafi zostać w trybie download.

**Bridge.** Repo jest na razie prywatne, więc ESPHome nie pobierze
`github://RadzuPL/esphome-rid`. Skopiuj `components/rid_bridge` do
`/config/esphome/components/rid_bridge` w Home Assistant i użyj:

```yaml
external_components:
  - source:
      type: local
      path: components
    components: [rid_bridge]
```
Pierwsze wgranie bridge'a idzie
przez USB: w panelu ESPHome *Install → Plug into this computer* albo
*Manual download* i obraz factory przez esptool pod 0x0. Kolejne aktualizacje
idą po Wi-Fi.

Bridge publikuje wersję firmware'u sniffera z `hello`, a sniffer wysyła je
tylko przy starcie. Jeśli *Sniffer firmware* zostaje nieznane, naciśnij **RST**
na snifferze, gdy bridge jest już online.

## 1. Sprawdzenie źródła Remote ID telefonem

Otwórz OpenDroneID OSM albo Drone Scanner obok źródła. W ciągu kilku sekund
powinno pojawić się jego ID i pozycja. Jeśli telefon nic nie widzi, najpierw
napraw źródło (zasilanie, włączone Remote ID, uprawnienia BLE aplikacji), bo
sniffer też go nie zobaczy.

To także najszybszy sposób na sprawdzenie prawdziwego drona: **jeśli aplikacja
na telefonie nie pokazuje Twojego drona, to on nie nadaje Remote ID**. Małe
drony klasy C0, takie jak DJI Neo, najpewniej w ogóle go nie nadają.

## 2. Wgranie sniffera i podgląd jego wyjścia

```sh
cd sniffer
idf.py set-target esp32s3        # albo esp32c6
idf.py build flash
```

Sniffer nadaje na **UART0**, a nie na konsoli USB:

- Płytki deweloperskie z układem USB-UART (np. ESP32-S3-DevKitC-1): użyj
  portu opisanego **UART**.
- S3 SuperMini i inne płytki tylko z natywnym USB: podłącz przejściówkę
  USB-UART 3,3 V do U0TXD/U0RXD (GPIO43/GPIO44 na S3, GPIO16/GPIO17 na C6)
  i GND.

Potem:

```sh
pip install pyserial
python3 tools/rid_monitor.py /dev/ttyUSB0
```

Oczekiwany wynik:

```
12:00:01 HELLO fw=0.1.0 chip=esp32s3 reset=poweron proto=1
12:00:02 DRONE TEST-DRONE-01          wifi_nan    rssi=-38 ch=6 52.123... h=30.0m op=TEST-OPERATOR
12:00:11 stat  up=10s drones=1 wifi_beacon=14 wifi_nan=15 ble_legacy=38 ble_lr=9 heap=180000
```

## 3. Kryteria zaliczenia

| Sprawdzenie | Zaliczone, gdy |
|---|---|
| `hello` po resecie | pojawia się raz, `fw` zgadza się z buildem |
| `stat` co 10 s | tak |
| `rx.wifi_nan` | rośnie, gdy nadaje źródło Wi-Fi NAN |
| `rx.wifi_beacon` | rośnie (wolniej, bo sniffer jest na kanale 6 tylko przez część czasu) |
| `rx.ble_legacy` | rośnie |
| `rx.ble_lr` | rośnie, gdy źródło nadaje BLE 5 Long Range, w przeciwnym razie zostaje 0 |
| ramka `drone` | są `id`, `lat`/`lon`, `h`, `op_id`; pozycja się zmienia |
| Źródło wyłączone | po ok. 60 s ramka `lost` z jego kluczem |
| Linie `bad CRC` | brak, poza chwilą tuż po resecie |

Który transport dostarczył ramkę, widać w polu `src`. Tracker podaje transport
ostatniej odebranej ramki, więc `src` zmienia się w miarę napływu różnych
transportów.

## 4. Bridge i Home Assistant

Gdy na drugiej płytce będzie firmware bridge'a (patrz README), ten sam test
powinien dawać zdarzenia `esphome.rid_drone` w Home Assistant (Narzędzia
deweloperskie → Zdarzenia → nasłuchuj `esphome.rid_drone`) i wartość 1 w
`Drones in range`.

## Rozwiązywanie problemów

| Objaw | Prawdopodobna przyczyna |
|---|---|
| Telefon widzi źródło, liczniki sniffera stoją na 0 | złe piny lub port UART; sniffer nie działa (brak `hello`) |
| Same linie `bad CRC` | zła prędkość (musi być 115200) |
| Liczniki `wifi_*` na 0, BLE działa | źródło nadaje tylko BLE albo Wi-Fi na innym kanale niż 6 |
| `ble_lr` zawsze 0 | źródło nie ma BLE 5 Long Range albo sniffer to nie S3/C6 |
| Dron nigdy nie znika | źródło nadal gdzieś działa |
