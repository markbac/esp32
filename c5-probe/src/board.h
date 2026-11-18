/**
 * @file board.h
 * @brief Hardware support for the Waveshare ESP32-C5-Touch-LCD-2.8.
 *
 * | Part   | Chip / bus                                                          |
 * |--------|---------------------------------------------------------------------|
 * | LCD    | ST7789, 240x320 portrait, SPI (SCLK 6, MOSI 7, CS 10, DC 9), 80 MHz |
 * | Touch  | CST3530 at 0x58 on I2C (SDA 0, SCL 1), INT GPIO5                    |
 * | IO     | CH32V003 expander at 0x24: LCD / touch reset, backlight PWM, battery ADC |
 * | Motion | QMI8658 accelerometer + gyro (0x6B / 0x6A)                         |
 * | Climate| SHTC3 temperature / humidity (0x70)                                 |
 *
 * Register details follow Waveshare's board_config library
 * (github.com/waveshareteam/ESP32-C5-Touch-LCD-2.8, examples/arduino).
 */
#pragma once
#include <Arduino.h>

namespace Board {

static constexpr int W = 240;  ///< panel width (native portrait)
static constexpr int H = 320;  ///< panel height

/** Bring up I2C, the IO expander, LCD, touch and sensors. False if the IO expander is missing. */
bool begin();

/** Send a whole 240x320 RGB565 frame (little-endian, as GFXcanvas16 stores it). */
void push(const uint16_t *frame);

/** Backlight 0..100 %. */
void backlight(uint8_t percent);

/** Touch: true while a finger is down; x, y in native portrait pixels. */
bool touch(int &x, int &y);

/** One accelerometer + gyro reading. */
struct Motion {
  float ax, ay, az;  ///< acceleration, g
  float gx, gy, gz;  ///< rotation, degrees per second
};
bool imu(Motion &m);                     ///< false if the IMU is absent
bool climate(float &tempC, float &rh);   ///< SHTC3; false if absent
bool battery(float &volts);              ///< through the IO expander's ADC (3:1 divider)

bool hasImu();
bool hasClimate();
bool hasTouch();

}  // namespace Board
