---
title: "ADR-008: Listen only"
status: Accepted
date: 2026-11-18
---

# ADR-008: Listen only

## Context

Hand-held radio tools often include attacks: deauthentication, jamming, Bluetooth spam, fake portals. They are illegal on networks and devices you do not own, and they break things rather than diagnose them.

## Decision

The probe only listens. Its transmissions are its own Wi-Fi connection, its scans, and the standard Zigbee beacon request. It detects the attacks instead.

## Consequences

- The detectors (deauth floods, evil twins, Karma, beacon floods, trackers) are the security features.
- Nothing in the firmware needs to be kept away from other users.
