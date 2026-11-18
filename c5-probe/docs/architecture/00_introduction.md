---
title: MeshLens C5 probe architecture
subtitle: How the probe firmware is built
author: Mark Bacon
version: "0.2"
status: Draft
document_number: C5-AD-001
description: The structure of the C5 probe firmware, its hardware, how it shares one radio, how it detects attacks, and the decisions behind it.
keywords: [ESP32-C5, MeshLens, Wi-Fi, Zigbee, Bluetooth, C4]
---

# Introduction

This document describes how the MeshLens C5 probe is built. It covers the hardware and the firmware modules, and how Wi-Fi, Bluetooth Low Energy (BLE) and IEEE 802.15.4 share one radio. It also covers how the probe recognises attacks, and why it is built this way. It is for whoever maintains the firmware or connects MeshLens to it.

The C4 chapters that follow are generated from the Structurizr model in `docs/architecture/workspace.dsl`. They cover the context, containers, components, three dynamic views (boot, adoption and a remote sniff), the deployment and the element catalogue. Change the model, not those chapters. `py-doc c4 up docs/architecture/workspace.dsl` opens it in Structurizr to arrange its views.

## What the probe does

The probe is a hand-held scanner for the home network. It joins the home Wi-Fi, watches the air on 2.4 and 5 GHz, lists Bluetooth devices and Zigbee or Thread networks, and raises alerts for attack patterns. It shows all of it on its own 2.8 inch touch screen, and serves it to MeshLens as JSON.

```mermaid title="What the probe sees"
flowchart LR
  subgraph air["Radio around the probe"]
    wifi["Wi-Fi 2.4 + 5 GHz<br/>access points, devices,<br/>probe requests, attacks"]
    ble["Bluetooth LE<br/>phones, tags, beacons"]
    zb["802.15.4<br/>Zigbee and Thread"]
  end
  probe(["C5 probe<br/>one shared radio"])
  wifi --> probe
  ble --> probe
  zb --> probe
  probe --> screen["Touch screen<br/>6 tabs"]
  probe --> api["JSON API<br/>for MeshLens"]
```

## Goals

- **See the radio as it is** where the problem is: Wi-Fi on both bands, Bluetooth and 802.15.4 from one hand-held device.
- **Explain, not just list**: security in words, devices marked as yours, alerts that say what happened.
- **Listen only**: the probe never sends attack traffic. Its only transmissions are its own Wi-Fi connection and the standard Zigbee beacon request.
- **Stay reachable** for MeshLens in the default mode, whatever the screen is doing.
- **Usable without a computer**: every setting, including the Wi-Fi network, can be changed on the screen.

## Principles

1. **One owner per resource.** One module decides what the radio does (Radio policy), one owns the screen (App), one owns the settings (Settings).
1. **Pages are data.** Each tab is a `Page` record of callbacks, so the tab bar, the radio demand and the availability in each mode follow from the record.
1. **Measure on the board.** Every limit in this document (memory, ping loss, frame rates) was measured on the probe, and the firmware has a serial console and a screen dump to make that easy.
1. **Say what is uncertain.** A tracker may be a phone, a deauthentication may be the mesh steering a device, the sniffer slows Wi-Fi. The screen and the API say so.
