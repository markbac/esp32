/**
 * @file display.h
 * @brief Frame buffer, orientation, backlight and screen dumps.
 *
 * Pages draw into one 240x320 RGB565 canvas in PSRAM. The canvas is rotated
 * (Adafruit GFX setRotation) rather than the panel, so the buffer and LCD
 * stay in native portrait order and only drawing coordinates and touch
 * input change. The whole frame is sent to the LCD each time (80 MHz SPI,
 * ~15 ms).
 */
#pragma once
#include <Arduino.h>

namespace Display {

/** Allocate the canvas, pick the starting orientation, show a splash. */
void begin();

/** Call from loop(): orientation from the motion sensor, backlight / dimming. */
void poll();

/** Send the canvas to the LCD. */
void push();

/** Note user activity (touch, movement, alert): undims the screen. */
void wake();

/** True while the backlight is dimmed (the first touch only wakes it). */
bool dimmed();

/** Apply a rotation now (0..3). Used by settings and the serial console. */
void setRotation(int r);

/** Write the raw frame to Serial: "#FRAME 240 320 <rotation>\n", bytes, "#END". */
void dumpFrame();

}  // namespace Display
