# C5 HOME page

Approved 27 December 2026.

## Why

The C5 probe lives next to the main PC. It should be useful at a glance (network, office
temperature, time) and switch the office lights, while keeping its Wi-Fi, Zigbee and
Bluetooth tools one tap away.

## What it does

- HOME fills the screen and is the first page after start-up. Top bar: network state and
  router ping, office temperature and humidity, clock. Middle: Ceiling, Floor lamp, Office
  lamp, All off. Bottom: latest alert (tap opens ALERTS) and TOOLS (opens WI-FI).
- A HOME tab leads back. After 60 s untouched the board returns to HOME by itself, but not
  while a scan, sniff, channel hop, pairing or the on-screen keyboard is active. The SPEED
  view gets 5 minutes, so its results can be read.
- A light button changes as it is tapped. If the light has not followed after 10 s (the lamps can take 6 s to report), or the
  change is refused, it goes back. A light that can't be reached is grey and can't be tapped.
- A temperature over 30 minutes old is grey.
- The network state is measured by the board (router, then internet), so it works when the
  server is down.
- Only red alerts pop up over HOME.
- Portrait: the same parts, with the light buttons stacked.

## Not included

The P1S printer (next), brightness and colour, editing the lights on the board.

## Approaches

| Way | Trade-off |
|---|---|
| **Through LumaBoard (chosen)** | Already switches these lights for the C6 clock. Needs LumaBoard running. |
| Straight to Home Assistant | A powerful token would live on the board. |
| A new service | Cleanest split between data and displays, too much for three lights and a thermometer. |

## Constraints

- The repository is public: the LumaBoard address lives in the git-ignored `secrets.h`.
- Internal memory is short (lowest seen: 16 KB free). The network task's stack goes in PSRAM,
  there is one request at a time, and no HTTPS.
- Everything runs only while HOME is open, so Wi-Fi measurements on other pages stay clean.
