# Omni UART tester on the ESP32-C5: design

Date: 2026-12-28. Approved in conversation, with the change that the tester takes the whole board
for now and the desk panel is put back afterwards.

## Why

Omni UART's simulator runs inside the PC. A real device on a real port also shows faults in opening
the port, timing, split messages and recovery. This gives Omni UART a device to be tested against.

## Goals

- The Waveshare ESP32-C5-Touch-LCD-2.8 answers as `IoTMultiSensor`, the made-up sensor in the
  public Omni UART repository (`examples/protocols/iot_multi_sensor.yaml`, on `origin/main`).
  `src/omniuart/core/multi_sensor.py` is the reference for how it behaves.
- All its commands work: readings, settings, error replies, reports, certificate (multipart),
  firmware image (stored in memory only, never installed) and event log.
- The screen shows the last request, the last reply, and counts of good and bad messages.
- Five faults, from touch buttons or from the PC, each used once on the next reply:
  no reply, late reply, bad checksum, cut-off message, noise before the reply.
- A PC script sets off each fault through Omni UART's own code, checks the reaction and prints
  pass or fail.

## Not goals

- Baud rate, parity and stop bits. The USB port ignores them. The device code takes bytes from any
  stream, so a wired UART can be added later.
- Wi-Fi, Bluetooth, and keeping settings after a power cut.
- Running beside the desk panel.
- Changes to the Omni UART repository.

## Must not happen

- Nothing from the private meter work appears here.
- Nothing is pushed without asking.
- No debug text on the USB port: it carries only protocol bytes.
- The backup is never committed, because it holds the Wi-Fi password.

## Approaches

1. **Firmware that implements the sensor (chosen).** Works with any Omni UART version and exercises
   the whole path. Costs a C++ copy of the sensor's behaviour, checked against the Python one.
2. **ESP32 passes bytes to the Python simulator on the PC.** Less firmware, but the PC would be
   testing itself and one USB port cannot be both ends.
3. **Plain echo device.** Quick, but tests only the port and none of the protocol.

## Parts

| Part | Job |
|------|-----|
| `src/sensor.h`, `sensor.cpp` | The sensor: bytes in, bytes out. No Arduino code, so it is tested on the PC |
| `src/faults.h` | Changes one reply according to the fault that is set |
| `src/main.cpp` | USB port, touch and screen |
| `src/board.*` | Copied from `c5-probe` |
| `tools/check.py` | The PC script |
| `test/` | PC tests, including the same requests sent to the C++ and Python sensors |

**Setting a fault from the PC:** a normal frame with command 0x7E and payload `TEST` + fault number
+ delay in ms (uint16, big endian). It is not in the protocol file. The word `TEST` stops the fuzzer
from setting a fault by accident. The reply is 0xFE with the good and bad message counts.

**Restart commands:** the sensor's state restarts, as in the simulator, but the board and its USB
port stay up.

**Readings:** the same made-up curves as the simulator, not the board's own sensors, so results
can be compared.

## Screen (240 x 320)

    OMNI UART TESTER        USB open
    good 128      bad 3
    -------------------------------
    IN   get_temperature
         C3 3C 00 02 10 02 01 ..
    OUT  answered, 4 ms
         C3 3C 00 04 90 41 AE ..
    -------------------------------
    [ No reply  ]  [ Late       ]
    [ Bad check ]  [ Cut off    ]
    [ Noise     ]  [ Clear      ]

A set fault is lit until it has been used.

## Installing and going back

1. Save the desk panel's 16 MB of flash to `c5-probe/backup/` in the main checkout and check its size.
2. Check the board's serial number (in `tools/boards.json`), then install the tester with esptool.
   `tools/boards.json` stays as it is, so the flash tool still ties this board to the desk panel.
3. To go back, write the saved image to address 0. This also brings back Wi-Fi and other settings.

## Done when

- The PC tests pass, and the C++ and Python sensors give the same answers.
- `check.py` passes every fault on the real board over COM4.
- Omni UART reads, writes, and transfers a file and the log with the board.
- The desk panel can be put back from the saved image.
