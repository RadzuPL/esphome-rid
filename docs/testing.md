🇵🇱 [Wersja polska](#wersja-polska)

# Bench testing with a fake drone

You do not need a real drone to test the sniffer. A spare ESP32 running
[`tools/rid-test-beacon`](../tools/rid-test-beacon) transmits a **fake** drone
over all four Direct Remote ID transports, and a phone app tells you whether the
transmitter itself works before you blame the sniffer.

> **Keep it on the desk.** The test beacon transmits at 2 dBm by default,
> uses the obviously fake ID `TEST-ESPHOME-RID-01` and is not a compliant Remote
> ID transmitter. Do not raise the power, do not take it outdoors and switch it
> off after the test: fake Remote ID broadcasts can confuse other receivers,
> including those of the authorities.

## What you need

| Item | Notes |
|---|---|
| Test beacon board | Any ESP32. **ESP32-S3, C3 or C6** transmits all four transports. A **classic ESP32** has no BLE 5, so it transmits Wi-Fi beacon, Wi-Fi NAN and BLE 4 legacy, but not BLE Long Range. |
| Sniffer board | ESP32-S3 or ESP32-C6 with the sniffer firmware. |
| USB-UART adapter (3.3 V) | Only if the sniffer board has no USB-UART chip on UART0 (for example the S3 SuperMini, which only has native USB). |
| Phone | Android with **OpenDroneID OSM** or **Drone Scanner** (Dronetag); Drone Scanner also exists for iOS. |
| ESP-IDF 5.5 | Or download the build artifacts from the GitHub Actions run. |

Phone limitations worth knowing: iOS receives only Bluetooth Remote ID. On
Android, Wi-Fi NAN and BLE Long Range work only if the phone's chipset supports
them (the OSM app shows this), and Android throttles Wi-Fi scans, so beacon
updates on the phone arrive every few seconds at best.

## 0. Flashing order with both boards on the desk

Order: **test beacon → sniffer → bridge.** Each step has its own check, so a
fault shows up where it starts.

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
partition table, app), so they always go to offset **0x0**. The release beacon
image flies around position 0/0. Build it locally (step 1) if you want the
circle near you. Builds of unreleased commits on `main` are under GitHub →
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
lines with `"id":"TEST-ESPHOME-RID-01"`. `tools/rid_monitor.py` shows the
same data in a nicer form if you do want a terminal. Disconnect the console
before you flash again, because only one program can hold the port.

**Flashing from the command line (alternative).**

```sh
gh release download -R RadzuPL/esphome-rid -p "esphome-rid-sniffer-esp32s3-v*.bin" -p "rid-test-beacon-esp32c3-v*.bin"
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

## 1. Flash the test beacon

```sh
cd tools/rid-test-beacon
idf.py set-target esp32s3        # or esp32, esp32c3, esp32c6
idf.py menuconfig                # "RID test beacon": circle center, radius, channel
idf.py build flash monitor
```

With the default 0/0 the drone flies in the Gulf of Guinea, which works but
looks odd on a map. To fly it near you without putting your coordinates in any
file or image (the released images also start at 0/0), send one line over the
beacon's USB port, for example from the [Web Serial terminal in Chrome or
Edge](https://googlechromelabs.github.io/serial-terminal/) at 115200 baud:

```
pos 52.2297 21.0122
```

The beacon moves that point 500 m in a random direction, stores only the
result in NVS and keeps it across restarts. Writing a release image at 0x0
from the browser erases it (the image covers the NVS area); `idf.py flash`
keeps it.
The drone circles there, with the operator at the circle center. The point you
typed is not stored. Options: `pos <lat> <lon> <distance_m>` (0 to 5000 m) and
`pos clear` (back to the built-in center). Sending `pos` again picks a new
direction. Alternatively set the center in `menuconfig` (degrees × 10⁷).

The monitor shows a warning line with the ID, channel and MAC. The beacon then:

| Transport | What it sends | Rate |
|---|---|---|
| Wi-Fi beacon | message pack (Basic ID, Location, Self-ID, System, Operator ID) | every 500 ms |
| Wi-Fi NAN | the same message pack as a NAN action frame | every 500 ms |
| BLE 4 legacy | one message per advert, rotating through the types | every 250 ms |
| BLE 5 Long Range | the message pack on Coded PHY | about once per second (S3/C3/C6 only) |

The fake drone flies a 50 m circle at 30 m height once per minute.

## 2. Check the beacon with the phone

Open OpenDroneID OSM or Drone Scanner next to the beacon. Within a few seconds
you should see `TEST-ESPHOME-RID-01`, operator `TEST-OPERATOR`, moving in a
circle. If the phone sees nothing, fix the beacon first (power, board, BLE
permission of the app); the sniffer will not see it either.

This is also the quickest way to check a real drone: **if the phone app does
not show your drone, it is not broadcasting Remote ID**. Small C0-class drones
such as the DJI Neo most likely do not broadcast it at all.

## 3. Flash the sniffer and watch its output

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
12:00:02 DRONE TEST-ESPHOME-RID-01    wifi_nan    rssi=-38 ch=6 52.123... h=30.0m op=TEST-OPERATOR
12:00:11 stat  up=10s drones=1 wifi_beacon=14 wifi_nan=15 ble_legacy=38 ble_lr=9 heap=180000
```

## 4. Pass criteria

| Check | Pass |
|---|---|
| `hello` after reset | appears once, `fw` matches the build |
| `stat` every 10 s | yes |
| `rx.wifi_nan` | grows while the beacon runs |
| `rx.wifi_beacon` | grows (slower: the sniffer is on channel 6 only part of the time) |
| `rx.ble_legacy` | grows |
| `rx.ble_lr` | grows if the beacon is S3/C3/C6, stays 0 with a classic ESP32 |
| `drone` frame | `id`, `lat`/`lon`, `h`, `op_id` present; position moves |
| Beacon switched off | `lost` frame for its key after about 60 s |
| `bad CRC` lines | none, apart from right after a reset |

To see which transport delivered a frame, look at `src`. The tracker reports the
transport of the most recent frame, so `src` changes as different transports
arrive.

## 5. Testing one transport at a time

Comment out the transport you do not want in `tools/rid-test-beacon/main/main.c`
(`wifi_task` or `ble_task`) and rebuild. This shows whether, for example, the
sniffer still picks up BLE Long Range while it is hopping Wi-Fi channels.

## 6. Bridge and Home Assistant

Once the bridge firmware is on the second board (see the README), the same test
should produce `esphome.rid_drone` events in Home Assistant (Developer tools →
Events → listen to `esphome.rid_drone`) and a `Drones in range` value of 1.

## Troubleshooting

| Symptom | Likely cause |
|---|---|
| Phone sees the beacon, sniffer counters stay 0 | wrong UART pins or port; sniffer not running (no `hello`) |
| Only `bad CRC` lines | wrong baud rate (must be 115200) |
| `wifi_*` counters 0, BLE fine | beacon on a channel other than 6, or Wi-Fi TX failing (check the beacon's log) |
| `ble_lr` always 0 | classic ESP32 used as beacon, or sniffer is not S3/C6 |
| Drone never times out | the beacon is still running somewhere |

---

## Wersja polska

[↑ English version](#bench-testing-with-a-fake-drone)

# Test na biurku z fałszywym dronem

Do testowania sniffera nie potrzebujesz prawdziwego drona. Zapasowe ESP32 z
[`tools/rid-test-beacon`](../tools/rid-test-beacon) nadaje **fałszywego**
drona wszystkimi czterema transportami Direct Remote ID. Aplikacja na telefonie
pokaże, czy sam nadajnik działa, zanim zaczniesz szukać błędu w snifferze.

> **Tylko na biurku.** Nadajnik testowy domyślnie pracuje z mocą 2 dBm, używa
> jawnie fałszywego ID `TEST-ESPHOME-RID-01` i nie jest zgodnym nadajnikiem
> Remote ID. Nie zwiększaj mocy, nie wynoś go na zewnątrz i wyłącz po teście:
> fałszywe rozgłoszenia Remote ID mogą mylić inne odbiorniki, także te
> należące do służb.

## Co jest potrzebne

| Element | Uwagi |
|---|---|
| Płytka nadajnika | Dowolne ESP32. **ESP32-S3, C3 lub C6** nadaje wszystkie cztery transporty. **Klasyczne ESP32** nie ma BLE 5, więc nadaje Wi-Fi beacon, Wi-Fi NAN i BLE 4 legacy, ale bez BLE Long Range. |
| Płytka sniffera | ESP32-S3 lub ESP32-C6 z firmware'em sniffera. |
| Przejściówka USB-UART (3,3 V) | Tylko gdy płytka sniffera nie ma układu USB-UART na UART0 (np. S3 SuperMini, który ma tylko natywne USB). |
| Telefon | Android z **OpenDroneID OSM** albo **Drone Scanner** (Dronetag); Drone Scanner jest też na iOS. |
| ESP-IDF 5.5 | Albo pobierz gotowe pliki z przebiegu GitHub Actions. |

Ograniczenia telefonów: iOS odbiera tylko Remote ID po Bluetooth. Na Androidzie
Wi-Fi NAN i BLE Long Range działają tylko wtedy, gdy obsługuje je chipset
telefonu (aplikacja OSM to pokazuje), a Android ogranicza skanowanie Wi-Fi, więc
aktualizacje beaconów przychodzą na telefon w najlepszym razie co kilka sekund.

## 0. Kolejność wgrywania, gdy obie płytki leżą na biurku

Kolejność: **nadajnik testowy → sniffer → bridge.** Każdy krok ma własne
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
Obraz nadajnika z release'u lata wokół pozycji 0/0. Jeśli chcesz, żeby kółko
latało koło Ciebie, zbuduj go lokalnie (krok 1). Buildy niewydanych commitów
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
z `"id":"TEST-ESPHOME-RID-01"`. Jeśli jednak chcesz terminal,
`tools/rid_monitor.py` pokazuje te same dane czytelniej. Przed ponownym
wgrywaniem rozłącz konsolę, bo port może trzymać tylko jeden program.

**Wgrywanie z linii poleceń (alternatywa).**

```sh
gh release download -R RadzuPL/esphome-rid -p "esphome-rid-sniffer-esp32s3-v*.bin" -p "rid-test-beacon-esp32c3-v*.bin"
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

## 1. Wgranie nadajnika testowego

```sh
cd tools/rid-test-beacon
idf.py set-target esp32s3        # albo esp32, esp32c3, esp32c6
idf.py menuconfig                # "RID test beacon": środek okręgu, promień, kanał
idf.py build flash monitor
```

Przy domyślnym 0/0 dron lata w Zatoce Gwinejskiej. Działa, ale na mapie
wygląda dziwnie. Żeby latał w pobliżu, bez wpisywania współrzędnych do
jakiegokolwiek pliku czy obrazu (obrazy z release'ów też startują od 0/0),
wyślij jedną linię przez port USB nadajnika, np. z [terminala Web Serial
w Chrome lub Edge](https://googlechromelabs.github.io/serial-terminal/),
115200 bodów:

```
pos 52.2297 21.0122
```

Nadajnik przesuwa ten punkt o 500 m w losowym kierunku, zapisuje w NVS tylko
wynik i pamięta go po restarcie. Wgranie obrazu z release'u pod 0x0
z przeglądarki go kasuje (obraz obejmuje obszar NVS), `idf.py flash` nie. Dron krąży tam, a operator stoi w środku
okręgu. Wpisany punkt nie jest nigdzie zapisywany. Opcje: `pos <lat> <lon>
<odległość_m>` (0 do 5000 m) oraz `pos clear` (powrót do wbudowanego środka).
Ponowne `pos` losuje nowy kierunek. Można też ustawić środek w `menuconfig`
(stopnie × 10⁷).

Monitor pokaże linię ostrzeżenia z ID, kanałem i adresem MAC. Potem nadajnik:

| Transport | Co nadaje | Częstotliwość |
|---|---|---|
| Wi-Fi beacon | paczka wiadomości (Basic ID, Location, Self-ID, System, Operator ID) | co 500 ms |
| Wi-Fi NAN | ta sama paczka jako ramka akcji NAN | co 500 ms |
| BLE 4 legacy | jedna wiadomość na rozgłoszenie, typy na zmianę | co 250 ms |
| BLE 5 Long Range | paczka wiadomości na Coded PHY | ok. raz na sekundę (tylko S3/C3/C6) |

Fałszywy dron lata po okręgu o promieniu 50 m na wysokości 30 m, jedno
okrążenie na minutę.

## 2. Sprawdzenie nadajnika telefonem

Otwórz OpenDroneID OSM albo Drone Scanner obok nadajnika. W ciągu kilku sekund
powinien pojawić się `TEST-ESPHOME-RID-01` z operatorem `TEST-OPERATOR`,
poruszający się po okręgu. Jeśli telefon nic nie widzi, najpierw napraw nadajnik
(zasilanie, płytka, uprawnienia BLE aplikacji), bo sniffer też go nie zobaczy.

To także najszybszy sposób na sprawdzenie prawdziwego drona: **jeśli aplikacja
na telefonie nie pokazuje Twojego drona, to on nie nadaje Remote ID**. Małe
drony klasy C0, takie jak DJI Neo, najpewniej w ogóle go nie nadają.

## 3. Wgranie sniffera i podgląd jego wyjścia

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
12:00:02 DRONE TEST-ESPHOME-RID-01    wifi_nan    rssi=-38 ch=6 52.123... h=30.0m op=TEST-OPERATOR
12:00:11 stat  up=10s drones=1 wifi_beacon=14 wifi_nan=15 ble_legacy=38 ble_lr=9 heap=180000
```

## 4. Kryteria zaliczenia

| Sprawdzenie | Zaliczone, gdy |
|---|---|
| `hello` po resecie | pojawia się raz, `fw` zgadza się z buildem |
| `stat` co 10 s | tak |
| `rx.wifi_nan` | rośnie, gdy nadajnik działa |
| `rx.wifi_beacon` | rośnie (wolniej, bo sniffer jest na kanale 6 tylko przez część czasu) |
| `rx.ble_legacy` | rośnie |
| `rx.ble_lr` | rośnie przy nadajniku S3/C3/C6, przy klasycznym ESP32 zostaje 0 |
| ramka `drone` | są `id`, `lat`/`lon`, `h`, `op_id`; pozycja się zmienia |
| Nadajnik wyłączony | po ok. 60 s ramka `lost` z jego kluczem |
| Linie `bad CRC` | brak, poza chwilą tuż po resecie |

Który transport dostarczył ramkę, widać w polu `src`. Tracker podaje transport
ostatniej odebranej ramki, więc `src` zmienia się w miarę napływu różnych
transportów.

## 5. Test jednego transportu naraz

Zakomentuj niepotrzebny transport w `tools/rid-test-beacon/main/main.c`
(`wifi_task` albo `ble_task`) i przebuduj. W ten sposób sprawdzisz na przykład,
czy sniffer łapie BLE Long Range, kiedy przełącza kanały Wi-Fi.

## 6. Bridge i Home Assistant

Gdy na drugiej płytce będzie firmware bridge'a (patrz README), ten sam test
powinien dawać zdarzenia `esphome.rid_drone` w Home Assistant (Narzędzia
deweloperskie → Zdarzenia → nasłuchuj `esphome.rid_drone`) i wartość 1 w
`Drones in range`.

## Rozwiązywanie problemów

| Objaw | Prawdopodobna przyczyna |
|---|---|
| Telefon widzi nadajnik, liczniki sniffera stoją na 0 | złe piny lub port UART; sniffer nie działa (brak `hello`) |
| Same linie `bad CRC` | zła prędkość (musi być 115200) |
| Liczniki `wifi_*` na 0, BLE działa | nadajnik na innym kanale niż 6 albo nie działa nadawanie Wi-Fi (sprawdź log nadajnika) |
| `ble_lr` zawsze 0 | nadajnik na klasycznym ESP32 albo sniffer to nie S3/C6 |
| Dron nigdy nie znika | nadajnik nadal gdzieś działa |
