---
title: "ADR-005: One radio policy, and radio modes"
status: Accepted
date: 2026-11-18
---

# ADR-005: One radio policy, and radio modes

## Context

Wi-Fi scans, the promiscuous monitor, Bluetooth scans and 802.15.4 all need the one radio. When each module decided for itself, a running scan made a speed test read 0.1 Mbit/s, and continuous 802.15.4 listening took the probe off the network.

## Decision

One module, Radio policy, decides every loop what each of them may do, from the radio mode (Both, Wi-Fi, Zigbee) and the visible page's demand. In Both mode the sniffer listens 400 ms in every 550 ms and 802.15.4 has low priority; in Zigbee mode it listens all the time with high priority.

## Consequences

- One table describes the behaviour, and the user chooses the trade-off.
- Zigbee sniffing still costs about 40 % of pings in Both mode and more in Zigbee mode. The screen and the API say so.
