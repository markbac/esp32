---
title: "ADR-001: Never disable 802.15.4"
status: Accepted
date: 2026-11-18
---

# ADR-001: Never disable 802.15.4

## Context

With Wi-Fi running, `esp_ieee802154_disable()` on the ESP32-C5 (Arduino-ESP32 3.3, ESP-IDF 5.5) left Wi-Fi deaf: scans found no networks and the link dropped. The state survived soft resets, an NVS erase and a bare scan sketch, and only a power cycle cleared it. Enabling 802.15.4 again healed it.

## Decision

Enable 802.15.4 once at start-up, right after Wi-Fi starts, and from then on only put it to sleep (`esp_ieee802154_sleep()`) between scans. Never call `esp_ieee802154_disable()`.

## Consequences

- Zigbee scans and sniffing leave Wi-Fi healthy: two scans in a row, then 33 to 35 access points found and the API answering.
- A board left deaf by an older firmware is healed by flashing this one.
- 802.15.4 stays registered with the coexistence scheme, so its priority is set at start-up (low, or high in Zigbee mode).
