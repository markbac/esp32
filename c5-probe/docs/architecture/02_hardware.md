# Hardware

The probe is a Waveshare ESP32-C5-Touch-LCD-2.8 board. Its module, the ESP32-C5-WROOM-1-N32R8, has one RISC-V core at 240 MHz, Wi-Fi 6 on both bands, Bluetooth 5 LE and IEEE 802.15.4. It has 32 MB of flash and 8 MB of pseudo-static RAM (PSRAM).

## Block diagram

```dot title="Board block diagram"
digraph board {
  rankdir=LR;
  node [shape=box, style="rounded,filled", fillcolor="#eef4fb", fontname="Helvetica", fontsize=11];
  edge [fontname="Helvetica", fontsize=9];

  subgraph cluster_module {
    label="ESP32-C5-WROOM-1-N32R8"; style="rounded"; color="#1168bd"; fontname="Helvetica";
    cpu [label="RISC-V core\n240 MHz", fillcolor="#85bbf0"];
    rf [label="Radio\nWi-Fi 2.4 / 5 GHz\nBLE 5\n802.15.4", fillcolor="#85bbf0"];
    flash [label="Flash 32 MB\n(16 MB used)"];
    psram [label="PSRAM 8 MB\nquad SPI 80 MHz"];
    usb [label="USB Serial/JTAG"];
    cpu -> rf [dir=both];
    cpu -> flash [dir=both];
    cpu -> psram [dir=both];
    cpu -> usb [dir=both];
  }
  lcd [label="ST7789 LCD\n240 x 320 IPS"];
  subgraph cluster_i2c {
    label="I2C 400 kHz (SDA 0, SCL 1)"; labelloc="b"; style="rounded,dashed"; color="#7a8ca3"; fontname="Helvetica"; fontsize=10;
    touch [label="CST3530 touch\n0x58, INT GPIO5"];
    io [label="CH32V003 IO expander\n0x24"];
    imu [label="QMI8658 IMU\n0x6B"];
    sht [label="SHTC3 temp / humidity\n0x70"];
  }
  bat [label="LiPo battery\n3:1 divider"];
  pc [label="PC\n(console, flashing)", shape=ellipse, fillcolor="#ffffff"];

  cpu -> lcd [label="SPI 80 MHz\nSCLK 6, MOSI 7, CS 10, DC 9"];
  cpu -> touch;
  cpu -> io;
  cpu -> imu;
  cpu -> sht;
  io -> lcd [label="reset, backlight PWM"];
  io -> touch [label="reset"];
  bat -> io [label="ADC"];
  usb -> pc [dir=both, label="USB-C"];
}
```

## The I2C bus

Five devices share one I2C bus at 400 kHz on GPIO 0 (SDA) and GPIO 1 (SCL). The IO expander comes first at start-up because the LCD and touch resets go through it.

```nwdiag title="I2C bus, 400 kHz"
nwdiag {
  network i2c {
    label = "I2C";
    esp32c5 [address = "controller", label = "ESP32-C5"];
    ch32 [address = "0x24", label = "CH32V003 IO"];
    cst [address = "0x58", label = "CST3530 touch"];
    qmi [address = "0x6B", label = "QMI8658 IMU"];
    shtc [address = "0x70", label = "SHTC3 climate"];
  }
}
```

| Line | Pin | Used for |
|---|---|---|
| SPI SCLK / MOSI | GPIO 6 / 7 | LCD (and the unused SD card) |
| LCD CS / DC | GPIO 10 / 9 | LCD |
| SD CS | GPIO 23 | held high so the SD card stays off the bus |
| Touch INT | GPIO 5 | touch interrupt (the firmware polls instead) |
| I2C SDA / SCL | GPIO 0 / 1 | IO expander, touch, IMU, climate |
| Expander EXIO0 / EXIO1 | – | touch reset / LCD reset |
| Expander PWM / ADC | – | backlight / battery voltage |

## Flash layout

The module has 32 MB of flash. The firmware uses a 16 MB layout to avoid 4-byte addressing, which leaves two 6.25 MB application slots.

```vega-lite title="Flash layout (16 MB)"
{
  "$schema": "https://vega.github.io/schema/vega-lite/v5.json",
  "width": 560, "height": 70,
  "data": {"values": [
    {"part": "boot + table", "start": 0, "size": 0.035},
    {"part": "nvs", "start": 0.035, "size": 0.02},
    {"part": "otadata", "start": 0.055, "size": 0.008},
    {"part": "app0 (firmware)", "start": 0.0625, "size": 6.25},
    {"part": "app1 (OTA)", "start": 6.3125, "size": 6.25},
    {"part": "spiffs (unused)", "start": 12.5625, "size": 3.375},
    {"part": "coredump", "start": 15.9375, "size": 0.0625}
  ]},
  "transform": [{"calculate": "datum.start + datum.size", "as": "end"}],
  "mark": {"type": "bar", "height": 40, "stroke": "white"},
  "encoding": {
    "x": {"field": "start", "type": "quantitative", "title": "MB", "scale": {"domain": [0, 16]}},
    "x2": {"field": "end"},
    "color": {"field": "part", "type": "nominal", "title": null, "sort": null}
  }
}
```

The firmware image is about 1.9 MB, so a slot is 30 % used.

## Memory

Internal RAM is about 300 KB and is shared by the Wi-Fi, Bluetooth and 802.15.4 drivers, the network stack and the tasks. The 240 x 320 frame buffer (150 KB) and the large tables live in PSRAM.

The stock Arduino framework keeps the Wi-Fi, TLS and Bluetooth host buffers in internal RAM. With Bluetooth running, a speed test then ran internal RAM down to 1.3 KB, one allocation from a crash. The firmware is therefore built with a recompiled framework that puts those buffers in PSRAM, see [ADR-003](#adr-003-psram-for-radio-and-tls-buffers). These are the lowest free internal RAM figures measured during a speed test:

```vega-lite title="Lowest free internal RAM during a speed test"
{
  "$schema": "https://vega.github.io/schema/vega-lite/v5.json",
  "width": 460, "height": 160,
  "data": {"values": [
    {"build": "Stock, 4 HTTPS streams", "kb": 1.3},
    {"build": "Stock, 2 streams", "kb": 10.2},
    {"build": "PSRAM build, 2 streams", "kb": 16.3},
    {"build": "PSRAM build, idle", "kb": 28.0}
  ]},
  "mark": {"type": "bar", "cornerRadiusEnd": 3},
  "encoding": {
    "y": {"field": "build", "type": "nominal", "sort": null, "title": null},
    "x": {"field": "kb", "type": "quantitative", "title": "KB free (minimum)"},
    "color": {"condition": {"test": "datum.kb < 5", "value": "#d9534f"}, "value": "#1168bd"}
  }
}
```

[[CAPTION:Table]] Memory use after start-up

| Region | Size | Used for |
|---|---|---|
| Internal RAM | ~300 KB | drivers, tasks, stacks; ~80 KB free after start-up |
| PSRAM | 8 MB | frame buffer, Wi-Fi monitor tables, Bluetooth table, Wi-Fi / TLS / NimBLE buffers |
| NVS | 20 KB | settings, MeshLens token and placement |
