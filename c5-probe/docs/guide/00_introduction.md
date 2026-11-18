---
title: MeshLens C5 probe user guide
subtitle: Using the hand-held Wi-Fi, Bluetooth and Zigbee probe
author: Mark Bacon
version: "0.2"
status: Draft
document_number: C5-UG-001
description: How to use the MeshLens C5 probe - its screens, settings, radio modes and detectors - and how to build and flash it.
keywords: [ESP32-C5, MeshLens, Wi-Fi, Zigbee, Bluetooth]
---

# Introduction

The MeshLens C5 probe is a hand-held scanner for the home network, built on a Waveshare ESP32-C5-Touch-LCD-2.8 board. Carry it to the room where the problem is, and it shows:

- your Wi-Fi link, every access point on 2.4 and 5 GHz, how crowded each channel is, and a speed test;
- every device seen on Wi-Fi, and devices searching for networks;
- Zigbee and Thread networks, the best channel for them, and the devices talking on a channel;
- Bluetooth devices and trackers, with a finder that says warmer or colder;
- alerts for attack patterns such as deauthentication floods and evil twins.

MeshLens finds the probe on the network, adopts it with a code shown on its screen, and reads everything through its JSON API. The probe only listens; it never sends attack traffic.

```mermaid title="Where the probe fits"
flowchart LR
  you([You]) -- touch --> probe["C5 probe<br/>in the room"]
  probe -- joins --> mesh["Home Wi-Fi<br/>mesh"]
  probe -. listens .-> air["Wi-Fi, Bluetooth,<br/>Zigbee / Thread"]
  ml["MeshLens<br/>on the PC"] -- "API (JSON)" --> probe
  mesh --- ml
```

## First start

1. Plug the probe into USB, or switch on its battery. It shows "MeshLens probe" while it starts.
1. It joins the network from `include/secrets.h` the first time, and the one chosen in SETUP after that. LINK shows the network, band and signal when it is joined, after about 15 seconds.
1. To use another network, open **SETUP**, then **WI-FI**, tap the network and type its password.
1. MeshLens lists the probe as new. Adopt it there, and type the 6-digit code that appears on the probe.

> **Tip:** turn the probe on its side for landscape. The screen follows after about half a second; lying flat keeps the last orientation.
