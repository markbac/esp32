# Software structure

The firmware is C++17 on Arduino-ESP32 3.3 (ESP-IDF 5.5), built with PlatformIO and the pioarduino platform. Each module is a namespace with a header that documents it for Doxygen, and a `.cpp` file. There are no classes with state across modules: each module owns its state behind functions.

## Layers

Each layer uses only the layers below it, with two exceptions that are callbacks. Input calls the app's tap and drag handlers, and the console drives the app like a finger would.

```dot title="Modules by layer"
digraph layers {
  rankdir=TB; newrank=true;
  node [shape=box, style="rounded,filled", fontname="Helvetica", fontsize=10, fillcolor="#eef4fb"];
  edge [color="#7a8ca3", arrowsize=0.6];

  subgraph cluster_ui { label="UI"; style="rounded"; color="#438dd5"; fontname="Helvetica";
    app; pages [label="page_wifi, page_devices,\npage_zigbee, page_ble,\npage_alerts, page_setup"]; keyboard; ui [label="ui (drawing kit)"]; wifi_diag [label="wifi_diag\n(shared library)"]; }
  subgraph cluster_service { label="Service"; style="rounded"; color="#438dd5"; fontname="Helvetica";
    probe [label="probe\n(discovery, API)"]; }
  subgraph cluster_radio { label="Radios"; style="rounded"; color="#438dd5"; fontname="Helvetica";
    radio [label="radio (policy)", fillcolor="#85bbf0"]; wifi_scan; air_monitor; ble_scan; zigbee_scan; }
  subgraph cluster_platform { label="Platform"; style="rounded"; color="#438dd5"; fontname="Helvetica";
    settings; net; sensors; display; input; console; }
  subgraph cluster_hw { label="Hardware"; style="rounded"; color="#438dd5"; fontname="Helvetica";
    board; }

  app -> pages; app -> radio; app -> display; pages -> ui; pages -> keyboard; pages -> wifi_diag;
  pages -> wifi_scan; pages -> air_monitor; pages -> ble_scan; pages -> zigbee_scan; pages -> settings; pages -> net;
  probe -> wifi_scan; probe -> air_monitor; probe -> ble_scan; probe -> zigbee_scan; probe -> settings;
  radio -> wifi_scan; radio -> air_monitor; radio -> ble_scan; radio -> zigbee_scan; radio -> settings;
  air_monitor -> wifi_scan; ble_scan -> air_monitor [label="alerts", fontsize=8];
  net -> settings; display -> sensors; display -> board; sensors -> board; input -> board;
  input -> app [style=dashed, label="callbacks", fontsize=8]; console -> app [style=dashed];
}
```

| Layer | Modules | Responsibility |
|---|---|---|
| Hardware | `board` | Registers and buses of the LCD, touch, IO expander, IMU and climate sensor |
| Platform | `settings`, `net`, `sensors`, `display`, `input`, `console` | Saved settings, the probe's own Wi-Fi link, sensor sampling, frame buffer and orientation, touch gestures, serial commands |
| Radios | `wifi_scan`, `air_monitor`, `ble_scan`, `zigbee_scan`, `radio` | The four kinds of observation, and the one policy that shares the radio between them |
| Service | `probe` | MeshLens identity, discovery, adoption and the JSON API |
| UI | `ui`, `keyboard`, `app`, `page_*`, `wifi_diag` | Drawing kit, keyboard, tab bar and frame loop, the seven tabs, the shared Wi-Fi pages |

## The page interface

A tab is a `Page`: a record of callbacks and nothing else. The app keeps the seven records in order and asks each one whether it is available. That builds the tab bar for the current radio mode. It asks the visible one what it needs from the radio, and passes it taps, drags and the draw call.

```plantuml title="Page, demand and settings"
@startuml
skinparam classAttributeIconSize 0
skinparam shadowing false
hide empty members

class Page <<struct>> {
  +label : const char*
  +icon : Ui::Icon
  +enter() / leave()
  +draw()
  +tap(x, y) / drag(dy)
  +demand(Radio::Demand&)
  +available() : bool
  +fullscreen() : bool
}
class "Radio::Demand" as Demand <<struct>> {
  +speedTest : bool
  +channelsPage : bool
  +networksPage : bool
  +bluetoothPage : bool
}
class "Settings::Config" as Config <<struct>> {
  +ssid, password
  +mode : Mode
  +bluetooth : bool
  +brightness, dimAfterS
  +rotation : Rotation
}
enum "Settings::Mode" as Mode {
  Both
  WiFi
  Zigbee
}
class App <<namespace>> {
  +begin() / poll()
  +open(Page)
  +tap(x, y) / drag(dy)
}
class Radio <<namespace>> {
  +update(Demand)
  +zigbeeAllowed() : bool
  +monitorAllowed() : bool
}
App o-- "6" Page : tabs
App ..> Radio : update(demand)
Page ..> Demand : fills
Radio ..> Config : reads mode
Config *-- Mode
@enduml
```

[[CAPTION:Table]] The seven pages

| Page | Views | Demand | Available when |
|---|---|---|---|
| WI-FI | LINK, NETWORKS, CHANNELS, SPEED | speed test on SPEED, its own scan on CHANNELS, fast scans on NETWORKS | always |
| DEVICES | CLIENTS, PROBES; HOP ALL action | – | mode is not Zigbee |
| ZIGBEE | SCAN, SNIFF | – | mode is not Wi-Fi |
| BT | ALL, TRACKERS, NAMED; find view | continuous Bluetooth scanning | Bluetooth is on |
| ALERTS | – | – | always |
| SETUP | PROBE, WI-FI, RADIO, SCREEN, ABOUT; keyboard | fast scans on WI-FI | always (full screen while typing) |

## Page anatomy

Every page has the same four parts. The tab bar sits outside the content area: at the bottom in portrait, down the right in landscape.

```ditaa title="Page anatomy (portrait, 240 x 320)"
+----------------------------------+
| [VIEW 1] [VIEW 2] [VIEW 3]       |  views: chips, y 3..27
+----------------------------------+
| Title                  status... |  header, rule at y 50
+----------------------------------+
| row                      63 dBm  |
| row                      66 dBm  |  content: drag to scroll,
| row                      70 dBm  |  tap a row for details
| row                         ...  |
|                                  |
| +------------------------------+ |
| |        ACTION BUTTON         | |  at most one
| +------------------------------+ |
+----------------------------------+
| WIFI DEVICES ZIGBEE BT ALERT SET |  tab bar, 42 px
+----------------------------------+
```

A detail view (a network, a device, a Bluetooth find) replaces the views row with a header and adds a BACK button. A new alert draws a banner over the bottom of the content on any page.

## Navigation map

```mermaid title="Tabs, views and details"
flowchart LR
  tabs((Tab bar))
  tabs --> wifi[WI-FI]
  tabs --> dev[DEVICES]
  tabs --> zb[ZIGBEE]
  tabs --> bt[BT]
  tabs --> al[ALERTS]
  tabs --> su[SETUP]

  wifi --> link[LINK] & nets[NETWORKS] & chan[CHANNELS] & speed[SPEED]
  nets -- tap --> apd[Access point detail]
  dev --> cl[CLIENTS] & pr[PROBES]
  cl -- tap --> cd[Device detail]
  dev -. action .-> hop[HOP ALL CHANNELS]
  zb --> scan[SCAN] & sniff[SNIFF]
  bt --> all[ALL] & trk[TRACKERS] & named[NAMED]
  all -- tap --> find[Find view]
  trk -- tap --> find
  su --> sp[PROBE] & sw[WI-FI] & sr[RADIO] & ss[SCREEN] & sa[ABOUT]
  sw -- tap network --> kb[Keyboard]
  banner{{Alert banner}} -- tap --> al
  pairing{{Pairing request}} --> sp
```

## Drawing

All drawing goes to one `GFXcanvas16` in PSRAM. The canvas is rotated with `setRotation`, not the panel, so the buffer and the LCD stay in native portrait order and only coordinates change. Input maps touches back through the same rotation. The frame is sent whole over SPI at 80 MHz, about 15 ms, every 250 ms, or every 40 ms while a finger is down.

The LINK, CHANNELS and SPEED pages come from the shared `wifi_diag` library, written for the C6 clock's own whole screen. The WI-FI page gives it a `SubCanvas`: an `Adafruit_GFX` that offsets and clips into the area under the views row, so the library needs no change to sit inside the page.
