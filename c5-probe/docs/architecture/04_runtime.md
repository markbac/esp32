# Runtime

## Start-up

The order matters in two places. The IO expander must answer before the LCD and touch can be reset. The 802.15.4 radio is enabled right after Wi-Fi starts and is never disabled again, see [ADR-001](#adr-001-never-disable-802154).

```plantuml title="Start-up sequence"
@startuml
skinparam shadowing false
skinparam sequenceMessageAlign center
participant "main" as M
participant "Settings" as S
participant "Board" as B
participant "Display" as D
participant "Net" as N
participant "ZigbeeScan" as Z
participant "AirMonitor" as A
participant "BleScan" as BL
participant "Probe" as P
participant "App" as AP

M -> S : begin()\nload NVS (secrets.h on first boot)
M -> B : begin()\nIO expander, LCD, touch, IMU, SHTC3
M -> D : begin()\ncanvas in PSRAM, rotation, splash
M -> N : begin()\nstation, both bands, no power save, join
M -> Z : begin()\nregister callbacks, enable, sleep
note right of Z : never esp_ieee802154_disable()
M -> A : begin()\ntables in PSRAM, promiscuous on
M -> BL : begin()\nNimBLE (host memory in PSRAM)
M -> P : begin()\nid, routes, HTTP server
M -> AP : begin()\ninput handlers, open WI-FI
... about 15 s ...
N -> N : got IP
P -> P : mDNS _hndprobe._tcp,\nUDP beacon every 30 s
@enduml
```

## The main loop

`loop()` calls each module's `poll()` in turn. Nothing blocks: scans, the speed test and the Zigbee scan run in their own FreeRTOS tasks or in the radio drivers, and report through state that `poll()` reads.

```mermaid title="One pass of loop()"
flowchart TD
  start([loop]) --> c[Console.poll<br/>serial commands]
  c --> i[Input.poll<br/>touch every 20 ms]
  i --> s[Sensors.poll<br/>IMU 10 Hz, climate 10 s]
  s --> d[Display.poll<br/>rotation, backlight]
  d --> n[Net.poll<br/>watchdog, rejoin]
  n --> a[App.poll]
  a --> a1[Page.demand]
  a1 --> a2[Radio.update<br/>mode + demand]
  a2 --> a3{frame due?<br/>250 ms, 40 ms touching}
  a3 -- yes --> a4[draw page, banner, tabs<br/>push 150 KB over SPI]
  a3 -- no --> r
  a4 --> r[WifiScan, WifiDiag, AirMonitor,<br/>BleScan, Probe .poll]
  r --> e([delay 2 ms])
```

[[CAPTION:Table]] Tasks and callbacks

| Runs in | What |
|---|---|
| Arduino loop task | everything above, including the HTTP server |
| Wi-Fi driver task | the promiscuous callback of the air monitor (headers parsed under a lock) |
| NimBLE host task | the Bluetooth discovery callback |
| 802.15.4 interrupt | receive, energy and transmit callbacks, copied into a ring |
| `zbscan` task | the Zigbee channel scan and the sniffer loop |
| wifi_diag test task | ping, DNS and download tests |

## Touch gestures

```mermaid title="Touch gesture states"
stateDiagram-v2
  [*] --> Up
  Up --> Down : finger down\n(wake the screen)
  Down --> Dragging : moved more than 8 px
  Down --> Up : lifted within 800 ms\n= tap (unless it woke a dim screen)
  Down --> Up : lifted after 800 ms\n= nothing
  Dragging --> Dragging : moved\n= drag(dy)
  Dragging --> Up : lifted
```

## The probe's Wi-Fi link

`Net` keeps the probe on its network. Scans wait until it is joined, because a scan during a connect makes the connect fail.

```mermaid title="Wi-Fi link states"
stateDiagram-v2
  [*] --> Joining : boot, or a new network chosen
  Joining --> Joined : got IP
  Joining --> Joining : not found (201)\nor wrong password (15, 204)
  Joined --> Joining : disconnected
  Joining --> Rejoin : down for 30 s
  Joined --> Rejoin : router silent for 40 s
  Rejoin --> Joining : disconnect and begin again
  Joined --> Hopping : HOP ALL CHANNELS
  Hopping --> Joining : stopped, or 3 min
  note right of Joined : background scans allowed;\npower saving off
```

## Adoption by MeshLens

MeshLens finds a probe by mDNS or by its UDP beacon. Adoption proves that whoever asks can see the probe's screen. The token that results is kept in NVS, and every later call must carry it.

```mermaid title="Adoption"
sequenceDiagram
  autonumber
  participant ML as MeshLens
  participant P as Probe API
  participant UI as Probe screen
  actor U as User
  P-->>ML: mDNS _hndprobe._tcp + UDP beacon (adopted: false)
  ML->>P: POST /api/adopt
  P->>UI: open SETUP > PROBE, show 6-digit code (5 min)
  U->>UI: reads the code
  U->>ML: types the code
  ML->>P: POST /api/adopt/confirm {code}
  alt code matches (3 tries)
    P->>P: save token in NVS
    P-->>ML: 200 {token}
    ML->>P: POST /api/placement {room, spot} (Bearer token)
  else wrong code
    P-->>ML: 403 wrong code
  end
```

```mermaid title="Adoption states"
stateDiagram-v2
  [*] --> New
  New --> Pairing : POST /api/adopt
  Pairing --> Adopted : right code
  Pairing --> New : 5 min, or 3 wrong codes
  Adopted --> Pairing : POST /api/adopt (to re-pair)
  Adopted --> New : FORGET MESHLENS\n(token and placement cleared)
```
