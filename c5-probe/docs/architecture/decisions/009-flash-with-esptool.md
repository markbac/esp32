---
title: "ADR-009: Flash with esptool"
status: Accepted
date: 2026-11-18
---

# ADR-009: Flash with esptool

## Context

`pio run -t upload` hung for over five minutes on this board. esptool writes the same image in about 6 s.

## Decision

Build with PlatformIO and flash the application with `python -m esptool --chip esp32c5 write-flash 0x10000 firmware.bin`. Write the bootloader, the partition table and `boot_app0.bin` too after a framework change or on a new board.

## Consequences

- Fast, reliable flashing; the commands are in the README.
- Opening the serial port with Data Terminal Ready (DTR) or Request To Send (RTS) set resets the C5, so the screenshot tool opens it with both low.
