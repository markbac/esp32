# c5-probe: MeshLens portable probe

Firmware for the **Waveshare ESP32-C5-Touch-LCD-2.8**: a hand-held Wi-Fi (2.4 + 5 GHz), Bluetooth LE
and Zigbee/Thread scanner and attack detector that MeshLens (`homenetworkdiag`) can find, adopt and read.
It listens only (plus the standard Zigbee beacon request); it never transmits attacks.

## Using it

It starts on **HOME**: network state, room temperature, clock and office light buttons, held for brightness, colour and effects (through LumaBoard,
`LUMABOARD_URL` in `secrets.h`), and a Bambu Lab printer's job with a page of its own. **Tools** opens the rest, and it returns to HOME after a minute untouched.

The tabs, chosen by icon: along the bottom in portrait, down the right in landscape. Every page has
the same shape: **views** (chips across the top), a **header** (title, live status on the right), the
**content** (drag lists to scroll; tap a row for details), and at most one **action button** at the bottom.
Detail views replace the chips and have a BACK button.

| Tab | Views | What you get |
|---|---|---|
| WI-FI | LINK, NETWORKS, CHANNELS, SPEED | Your connection and router ping; every access point on both bands (tap: BSSID, channel and width, standards, security, key management, ciphers, PMF, WPS, country, devices, hidden name, signal history); channel crowding; ping / DNS / download test |
| DEVICES | CLIENTS, PROBES | Every device seen talking to an access point (mesh units and private addresses marked; tap for details); devices searching for networks by name. **HOP ALL CHANNELS** leaves your Wi-Fi for up to 3 minutes to listen on every channel |
| ZIGBEE | SCAN, SNIFF | Channel energy 11–26 with your Wi-Fi overlap, Zigbee / Thread networks, best channel; live sniffer listing the devices on one channel |
| BT | ALL, TRACKERS, NAMED | Bluetooth LE devices and trackers (Find My, SmartTag, Tile, Google Find My, Chipolo). Tap one to **find** it: signal, proximity, warmer / colder, last minute |
| ALERTS | – | Deauth floods, evil twins, Karma access points, beacon floods, access points disconnecting devices, trackers that stay near. A banner shows new alerts on any page |
| SETUP | PROBE, WI-FI, RADIO, SCREEN, ABOUT | MeshLens pairing code, placement, Forget; **the probe's Wi-Fi network** (pick from the list, type the password on the on-screen keyboard, or a hidden network by name); radio mode and Bluetooth; brightness, screen timeout, orientation; firmware, battery, memory |

Settings are saved in flash. On first boot the Wi-Fi network comes from `include/secrets.h`.

### Radio modes (SETUP > RADIO)

One RF front end is shared by Wi-Fi, Bluetooth and 802.15.4, so the mode decides who gets it:

| Mode | Wi-Fi monitor + scans | 802.15.4 | Trade-off |
|---|---|---|---|
| **Both** (default) | on | on demand; sniffer listens 400 ms in every 550 ms | Wi-Fi is slower while sniffing |
| **Wi-Fi** | on | never; ZIGBEE tab hidden; API returns 409 | best Wi-Fi monitoring |
| **Zigbee** | off; DEVICES tab hidden | priority; sniffer continuous | probe mostly unreachable over Wi-Fi while sniffing |

Bluetooth scanning is a separate on / off setting. Speed tests always get the radio to themselves.

### What the detectors can and can't see

- The Wi-Fi monitor listens on your network's channel; other channels only during HOP ALL. Payloads
  are encrypted and never read.
- Access points disconnect devices on purpose (band steering, roaming): a handful from your own mesh is
  a notice. Protected (PMF) disconnects can't be forged and are ignored.
- Android phones also advertise Google Find My, so not every "tracker" is a tag.

## The API

REST-style JSON over HTTP on port 80, fully described in **[docs/api/openapi.yaml](docs/api/openapi.yaml)**
(OpenAPI 3.1: load it into Swagger UI / Postman / a code generator). Discovery is mDNS
`_hndprobe._tcp` plus a UDP broadcast to port 47800 every 30 s. Adoption gives a bearer token.

It is **request / response only**: the probe scans on its own schedule and `GET` returns the latest
results (`age_s` says how old). There is no push yet; the natural next step is Server-Sent Events at
`/api/events` (alerts, scan finished), which would need the async web server. Endpoints are not
versioned yet (`/api/v1` would be the time to add that, before MeshLens depends on them).

## Code structure

```
src/
  main.cpp            start-up order and the loop
  board.*             LCD, touch, IO expander, IMU, climate, battery
  settings.*          NVS-backed settings (Wi-Fi network, mode, Bluetooth, screen)
  net.*               the probe's Wi-Fi station: join, watchdogs, status
  link_watch.h        notices Wi-Fi that is joined but carries nothing (test/test_link.cpp runs on a PC)
  sensors.*           motion / climate / battery sampling
  display.*           frame buffer, orientation, backlight, screen dump
  input.*             touch -> tap / drag in screen coordinates
  console.*           serial commands
  radio.*             radio-sharing policy (mode + what the page needs)
  wifi_scan.*         access-point scans with history
  air_monitor.*       promiscuous monitor: clients, probes, beacon security, alerts
  ble_scan.*          Bluetooth LE scanner, tracker detection, finder
  zigbee_scan.*       802.15.4 channel scan and sniffer
  probe.*             MeshLens identity, discovery, adoption, HTTP API
  ui.*                drawing kit: layout, chips, header, rows, icons, SubCanvas
  keyboard.*          on-screen keyboard
  app.*               tabs, alert banner, page dispatch, frame loop
  printer_*.h, page_printer.cpp the 3D printer's panel and page
  desk.*, desk_data.h HOME's lights, temperature and network state (test/test_desk.cpp runs on a PC)
  lamp_data.h         one lamp's brightness, white, colour and effects (test/test_lamp.cpp runs on a PC)
  pages.h, page_*.cpp the seven tabs (each a `Page` of callbacks)
../shared/wifi_diag   LINK / CHANNELS / SPEED pages, shared with the C6 clock
docs/api/openapi.yaml     API description
tools/screen.py       screenshots and taps over serial
```

Each page is a `Page` record (label, icon, enter / leave / draw / tap / drag, radio `demand`,
`available` for the mode, `fullscreen`), so the app builds the tab bar from what is available and
the radio policy from what the visible page needs. Every header is documented for Doxygen
(`doxygen` in this folder writes `build/doxygen/html`).

## Documentation

Built with [py-doc](https://github.com/markbac/py-doc) from `docs/` (`py-doc.yml`): `py-doc lint docs`, then
`py-doc build` writes Word, HTML and PDF to `build/docs`:

| Document | Sources |
|---|---|
| User guide | `docs/guide/` - screens, settings and radio modes, detectors, console, build and flash; glossary |
| Architecture | `docs/architecture/` - C4 chapters generated from `workspace.dsl` (context, containers, three component views, boot / adoption / remote-sniff dynamic views, deployment), hardware, software structure, runtime, radio sharing, frame formats and detection, nine ADRs |
| API reference | `docs/api/` - discovery and adoption, then the reference generated from `openapi.yaml` (checked by Redocly) |
| Poster | `docs/poster/probe-poster.md` - landscape A1 with live screenshots; `py-doc poster probe --pdf` writes HTML and PDF |

`py-doc c4 up docs/architecture/workspace.dsl` opens the C4 model in Structurizr to arrange its views
(layouts are saved to `workspace.json`). The Structurizr image is pinned in `c4-images.lock`.

## Build and flash

Copy `include/secrets.example.h` to `include/secrets.h`. `pio run` builds. The framework is
recompiled with Wi-Fi, TLS and Bluetooth buffers in PSRAM (`custom_sdkconfig`): the first build takes
~20 minutes, and if it ends with a `.sconsign` error just run `pio run` again. PSRAM has to be declared
on the board (`board_build.extra_flags`, `psram_type`) or the rebuilt framework turns it off.

`pio run -t upload` has hung on this board, so flash with esptool (close Eaton UPS Companion first, it
holds COM ports):

```
python -m esptool --chip esp32c5 --port COM4 --baud 921600 write-flash -z 0x10000 .pio/build/waveshare_c5_lcd28/firmware.bin
```

After a framework change, or on a new board, also write `0x2000 bootloader.bin 0x8000 partitions.bin
0xe000 boot_app0.bin`.

## Serial console

| Command | |
|---|---|
| `i` / `a` | status line / accelerometer |
| `s` / `z` | Wi-Fi scan / Zigbee scan now |
| `net SSID<TAB>PASSWORD` | join and save a network (provisioning over USB) |
| `mode both` / `wifi` / `zigbee` | radio mode |
| `r 0..3` / `r a` | lock rotation / automatic |
| `t X Y` / `g DY` | tap / drag (screen coordinates) |
| `d` | dump the screen |

`python tools/screen.py COM4 out.png "t 220 299" --wait 2` taps SETUP (portrait) and saves a
screenshot. Open the port with DTR/RTS low (the script does) or the C5 resets.

## Gotchas found

- **Never call `esp_ieee802154_disable()` while Wi-Fi runs** (Arduino 3.3 / IDF 5.5 on the C5): Wi-Fi goes
  deaf until a power cycle. 802.15.4 is enabled once at boot and only ever put to sleep.
- A Wi-Fi scan while the station is connecting makes the connect fail.
- `WiFi.channel()` returns the channel being scanned during a scan; use `Net::channel()`.
- Wi-Fi modem sleep with the radio shared lost 40–70 % of pings: power saving is off.
- Stock framework: Bluetooth + HTTPS downloads exhausted internal RAM; hence the PSRAM rebuild and
  two download streams.
