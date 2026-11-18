/**
 * @file sensors.h
 * @brief Motion (QMI8658), climate (SHTC3) and battery readings.
 *
 * Samples the accelerometer at 10 Hz (smoothed gravity for orientation,
 * movement for waking the screen) and climate / battery every 10 s, and
 * publishes them in Probe::env for the API.
 */
#pragma once
#include <Arduino.h>

namespace Sensors {

/** Call from loop(); does its own timing. */
void poll();

/** Smoothed gravity in g (for orientation). */
void gravity(float &ax, float &ay, float &az);

/** True while the probe is being moved (and for 3 s after). */
bool moving();

/** millis() of the last movement, 0 if never. */
uint32_t lastMovement();

}  // namespace Sensors
