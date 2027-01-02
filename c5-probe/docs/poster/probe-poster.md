---
title: MeshLens C5 probe
subtitle: Wi-Fi, Bluetooth and Zigbee in one hand, where the problem is
byline: Mark Bacon · ESP32-C5 firmware for the MeshLens home network toolkit
orientation: landscape
paper: a1
columns: 3
document_number: C5-PO-001
version: "0.2"
footer:
  left: MeshLens C5 probe
  centre: Waveshare ESP32-C5-Touch-LCD-2.8
  right: Firmware 0.2
  qr: https://github.com/markbac/esp32
  qr-label: Source and docs
---

## Key figures {.stats}

| Value | Label |
|---|---|
| 3 radios | Wi-Fi 6, Bluetooth LE, 802.15.4 |
| 2.4 + 5 GHz | both Wi-Fi bands |
| 6 tabs | touch, portrait or landscape |
| 13 | JSON API endpoints |

## Why a probe {.abstract}

A PC on a cable cannot see what the radio sees in the bedroom upstairs. The C5 probe is a hand-held listener: carry it to the room. It shows your Wi-Fi link, every network and device, Zigbee and Thread networks, Bluetooth trackers, and attack patterns. **MeshLens** finds it on the network and reads it all as JSON.

## 1. Screens: everything on 2.8 inches {.wide}

```gallery cols=5
images/1_link.png | WI-FI > LINK: signal, ping, last 2 minutes
images/2_networks.png | NETWORKS: both bands, yours marked
images/3_devices.png | DEVICES: who talks to which access point
images/4_zigbee.png | ZIGBEE: channel energy, networks, best channel
images/5_bt.png | BT: devices and trackers, with a finder
```

## 2. Hardware: one board, no wires

```cards cols=2 style=top
ESP32-C5 | RISC-V 240 MHz, 8 MB PSRAM, 32 MB flash | navy | icon=mdi:chip
One radio | Wi-Fi 6 (2.4 and 5 GHz), BLE 5, IEEE 802.15.4 | blue | icon=tabler:antenna
Touch screen | 2.8 inch IPS, 240 x 320, ST7789 + CST3530 | green | icon=tabler:device-mobile
Sensors | Motion, temperature and humidity, battery | amber | icon=tabler:temperature
```

```memory
0x0000_0000 | 64 KB | Boot, table, NVS | navy
0x0001_0000 | 6400 KB | Firmware (1.9 MB used) | blue
0x0065_0000 | 6400 KB | Second slot (updates) | grey
0x00C9_0000 | 3456 KB | Spare | green
0x00FF_0000 | 64 KB | Core dump | brown
```

## 3. Radio: one antenna, three jobs

Wi-Fi, Bluetooth and Zigbee take turns on one radio. One module decides who goes first, from the mode you choose:

```compare
| Both | Wi-Fi | Zigbee
Wi-Fi monitor | on | on | off
Zigbee sniffer | in bursts | never | continuous
Reachable while sniffing | mostly | yes | barely
```

> [!TIP]
> Speed tests always get the radio to themselves: a scan during a test cut it from 13 to 0.1 Mbit/s.

## 4. Zigbee: pick a channel clear of Wi-Fi

```spectrum mode=channels title="Your Wi-Fi beside the Zigbee channels" from=2400 to=2485
Wi-Fi 9 (yours) | 2452 | 20 | blue
Zigbee 11 | 2405 | 2 | amber
Zigbee 15 | 2425 | 2 | green
Zigbee 20 | 2450 | 2 | red
Zigbee 25 | 2475 | 2 | green
```

The scan measures all 16 channels, asks for beacons, and names the networks: Zigbee PANs, Thread network names, and whether they accept new devices.

## 5. Detectors: listen, never attack

```cards cols=2 style=label
Deauth flood | Many forged disconnects; protected frames cannot be forged
Evil twin | Your network's name with weaker security
Karma | One access point answering for any name
Tracker near you | A tag that stays with you for 20 minutes
```

> [!NOTE]
> Your own mesh disconnects devices on purpose to steer them. A handful from your mesh is a notice, not an alarm.

## 6. MeshLens: find, adopt, read

```steps
Announce | The probe sends mDNS and a UDP beacon | navy
Ask | MeshLens calls POST /api/adopt | blue
Show | A 6-digit code appears on the probe's screen | amber
Confirm | You type the code; MeshLens gets a token | green
Read | Wi-Fi, devices, alerts, Bluetooth and Zigbee as JSON | navy
```

```terminal title="REST JSON, described in OpenAPI 3.1"
$ curl c5-display.local/api/info
{"chip":"ESP32-C5","mode":"Both",
 "wifi":{"ssid":"MH-Pvt","channel":100,"rssi":-63}}
```

## 7. Firmware: layers, one owner each

```stack
UI | 6 tabs | Pages are records of callbacks | navy
Service | API | Discovery, adoption, JSON | blue
Radios | 4 + policy | Wi-Fi scan, air monitor, BLE, 802.15.4 | green
Platform | 6 | Settings, network, display, input, sensors, console | amber
Hardware | board | LCD, touch, IO expander, sensors | grey
```

## 8. Measured: what we learned on the bench

```chart type=bar title="Pings lost to the probe" unit=" %"
Power saving on | 55
Power saving off | 0
Sniffing, Both mode | 40
Sniffing, Zigbee mode | 62
```

```highlight
16 KB | Lowest free RAM in a speed test | was 1.3 KB before buffers moved to PSRAM | good
0 | Times 802.15.4 is disabled | disabling it left Wi-Fi deaf until a power cycle
```

## In short {.summary}

One hand-held probe sees the whole radio picture of a room, explains it on its own screen, and hands it to MeshLens.

### Carry it

Wi-Fi on both bands, Bluetooth and Zigbee, measured where the problem is.

### Trust what it says

It marks your own network, says when a cause may be innocent, and never transmits an attack.

### Build on it

Settings on the screen, an OpenAPI description, C4 architecture and nine decision records.
