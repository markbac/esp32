/**
 * @file sensors.cpp
 * @brief Sensor sampling and smoothing.
 */
#include "sensors.h"

#include "board.h"
#include "probe.h"

namespace Sensors {

static float base[3] = {0, 0, 1};
static bool haveBase = false;
static uint32_t movedAt = 0;

static void sampleMotion() {
  Board::Motion m;
  if (!Board::imu(m)) return;
  if (!haveBase) {
    base[0] = m.ax, base[1] = m.ay, base[2] = m.az;
    haveBase = true;
  }
  float d = fabsf(m.ax - base[0]) + fabsf(m.ay - base[1]) + fabsf(m.az - base[2]);
  float rot = fabsf(m.gx) + fabsf(m.gy) + fabsf(m.gz);
  for (int i = 0; i < 3; i++) base[i] += 0.1f * ((&m.ax)[i] - base[i]);  // low-pass: gravity
  if (d > 0.08f || rot > 25) movedAt = millis();
  Probe::env.ax = m.ax, Probe::env.ay = m.ay, Probe::env.az = m.az;
  Probe::env.moving = moving();
}

void poll() {
  static uint32_t lastImu = 0, lastEnv = 0;
  uint32_t now = millis();
  if (now - lastImu >= 100) {
    lastImu = now;
    sampleMotion();
  }
  if (lastEnv == 0 || now - lastEnv >= 10000) {
    lastEnv = now;
    float t, rh, v;
    if (Board::climate(t, rh)) Probe::env.tempC = t, Probe::env.rh = rh;
    if (Board::battery(v)) Probe::env.battV = v;
  }
}

void gravity(float &ax, float &ay, float &az) {
  if (!haveBase) {  // first call before poll(): read once
    Board::Motion m;
    if (Board::imu(m)) base[0] = m.ax, base[1] = m.ay, base[2] = m.az, haveBase = true;
  }
  ax = base[0], ay = base[1], az = base[2];
}

bool moving() { return movedAt && millis() - movedAt < 3000; }
uint32_t lastMovement() { return movedAt; }

}  // namespace Sensors
