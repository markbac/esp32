# Serial console, building and flashing

## Serial console

The probe answers simple commands on its USB serial port at 115200 baud. Open the port with Data Terminal Ready (DTR) and Request To Send (RTS) low, or the ESP32-C5 resets.

[[CAPTION:Table]] Console commands

| Command | Does |
|---|---|
| `i` | status: Wi-Fi, address, channel, signal, mode, rotation, uptime, memory |
| `a` | accelerometer reading |
| `s` / `z` | Wi-Fi scan / Zigbee scan now |
| `net NAME<TAB>PASSWORD` | join a network and save it |
| `mode both`, `mode wifi`, `mode zigbee` | radio mode |
| `r 0` to `r 3` / `r a` | lock the rotation / automatic |
| `t X Y` / `g DY` | tap at X,Y / drag by DY pixels, in screen coordinates |
| `d` | dump the screen |

`tools/screen.py` sends commands and saves the screen as a PNG, turned the way the probe is held:

```bash
python tools/screen.py COM4 setup.png "t 220 299" --wait 2
```

```mermaid title="A screenshot over serial"
sequenceDiagram
  participant T as screen.py
  participant C as Console
  participant D as Display
  T->>C: t 220 299 (tap SETUP)
  C->>C: App.tap(220, 299)
  T->>C: d
  C->>D: dumpFrame()
  D-->>T: #FRAME 240 320 0, 153600 bytes, #END
  T->>T: RGB565 to PNG, rotate, scale x2
```

## Building and flashing

```mermaid title="Build and flash"
flowchart LR
  s[secrets.h<br/>first network] --> b[pio run]
  b -- "first time: framework<br/>rebuilt, ~20 min" --> f[firmware.bin]
  f --> e[esptool write-flash<br/>0x10000 firmware.bin]
  e --> p([Probe restarts])
  b -. ".sconsign error" .-> b
```

1. Copy `include/secrets.example.h` to `include/secrets.h` and fill in the first network.
1. `pio run` builds. The first build recompiles the framework with its buffers in PSRAM and takes about 20 minutes. If it ends with a `.sconsign` error, run it again.
1. Close Eaton UPS Companion if it runs: it holds COM ports.
1. Flash with esptool, which takes about 6 seconds:

```bash
python -m esptool --chip esp32c5 --port COM4 --baud 921600 write-flash -z 0x10000 .pio/build/waveshare_c5_lcd28/firmware.bin
```

After a framework change, or on a new board, also write the bootloader at `0x2000`, the partition table at `0x8000` and `boot_app0.bin` at `0xe000`.

> **Warning:** if Wi-Fi finds no networks at all after flashing an old firmware, switch the probe off completely (USB and battery) and on again. See the architecture document, ADR-001.

## Documentation

This guide, the architecture and the API reference are built with py-doc from `docs/`:

```bash
py-doc lint docs
py-doc build
```

The Word, HTML and PDF files are written to `build/docs`. `doxygen` writes the code reference to `build/doxygen/html`.
