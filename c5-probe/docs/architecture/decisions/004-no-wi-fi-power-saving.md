---
title: "ADR-004: No Wi-Fi power saving"
status: Accepted
date: 2026-11-18
---

# ADR-004: No Wi-Fi power saving

## Context

With Wi-Fi modem sleep on and the radio shared with the monitor and Bluetooth, the probe lost 40 to 70 % of pings and many API calls from MeshLens. Battery life is not a concern for the probe.

## Decision

Turn modem sleep off at start-up (`WiFi.setSleep(false)`) and keep it off. The screen stays on by default too, with dimming as a setting.

## Consequences

- No ping loss in normal use (16 ms average to the PC), and the API answers at once.
- Higher power draw; the probe is usually on USB.
