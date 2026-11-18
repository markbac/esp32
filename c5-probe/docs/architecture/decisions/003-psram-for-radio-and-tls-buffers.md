---
title: "ADR-003: PSRAM for radio and TLS buffers"
status: Accepted
date: 2026-11-18
---

# ADR-003: PSRAM for radio and TLS buffers

## Context

The stock Arduino framework keeps Wi-Fi, lwIP, TLS (mbedTLS) and NimBLE buffers in internal RAM. With Bluetooth running, a speed test with four HTTPS download streams ran free internal RAM down to 1.3 KB. With two streams it fell to 10 KB, too little for the TLS handshake, and the download failed.

## Decision

Recompile the framework (pioarduino `custom_sdkconfig`) with `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP`, `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC` and `CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_EXTERNAL`, keep 32 KB of internal RAM in reserve, and download with two streams and a 32 KB TCP window.

## Consequences

- The lowest free internal RAM during a speed test is 16 KB, and the test reaches 12 to 14 Mbit/s.
- The first build takes about 20 minutes.
- PSRAM must be declared on the board (`board_build.extra_flags`, `psram_type`), or the rebuilt framework turns it off and the firmware crashes at start-up.
- The partition table must be a local file.
