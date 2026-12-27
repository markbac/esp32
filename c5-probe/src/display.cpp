/**
 * @file display.cpp
 * @brief Canvas, rotation and backlight.
 */
#include "display.h"

#include "board.h"
#include "probe.h"
#include "sensors.h"
#include "settings.h"
#include "ui.h"

using namespace Ui;

namespace Display {

static uint32_t lastActivity = 0;
static uint8_t shownLevel = 255;

// Which accelerometer reading means which way up: rotation r is used while
// gravity points along GRAVITY_AXIS[r] (0 = x, 1 = y) with sign GRAVITY_SIGN[r].
// The QMI8658 sits on the back: seen from the front in portrait (rotation 0) its
// +x points down and its +y left. At rest it reads +1 g on the axis pointing up.
static const uint8_t GRAVITY_AXIS[4] = {0, 1, 0, 1};
static const int8_t GRAVITY_SIGN[4] = {-1, -1, +1, +1};

/** Rotation for a gravity reading, or -1 when lying flat / unclear. */
static int rotationFor(float ax, float ay, float az) {
  float h[2] = {ax, ay};
  int axis = fabsf(ax) > fabsf(ay) ? 0 : 1;
  float g = h[axis];
  if (fabsf(az) > 0.75f || fabsf(g) < 0.6f || fabsf(h[1 - axis]) > 0.5f) return -1;
  for (int r = 0; r < 4; r++)
    if (GRAVITY_AXIS[r] == axis && (g > 0) == (GRAVITY_SIGN[r] > 0)) return r;
  return -1;
}

void setRotation(int r) {
  r &= 3;
  if (r == rotation && canvas->getRotation() == r) return;
  rotation = r;
  canvas->setRotation(r);
  SW = canvas->width();
  SH = canvas->height();
  layout(false);
  Serial.printf("# rotation %d (%s)\n", r, landscape() ? "landscape" : "portrait");
}

void begin() {
  canvas = new GFXcanvas16(Board::W, Board::H);
  if (!canvas->getBuffer()) Serial.println("# frame buffer allocation FAILED");
  u8f.begin(*canvas);
  u8f.setFontMode(1);

  int r0 = (int)Settings::get().rotation;
  if (r0 < 0) {
    float ax, ay, az;
    Sensors::gravity(ax, ay, az);
    r0 = max(0, rotationFor(ax, ay, az));
  }
  rotation = -1;
  setRotation(r0);

  canvas->fillScreen(BLACK);
  textC(u8g2_font_helvB12_tr, WHITE, SW / 2, SH / 2 - 20, "MeshLens probe");
  textC(u8g2_font_helvR08_tr, GREY, SW / 2, SH / 2, "starting...");
  push();
  Board::backlight(Settings::get().brightness);
  shownLevel = Settings::get().brightness;
  wake();
}

static void updateOrientation() {
  static int candidate = -1;
  static uint32_t since = 0;
  int pref = (int)Settings::get().rotation;
  if (pref >= 0) {  // locked in settings
    setRotation(pref);
    return;
  }
  float ax, ay, az;
  Sensors::gravity(ax, ay, az);
  int want = rotationFor(ax, ay, az);
  if (want < 0 || want == rotation) {
    candidate = -1;
    return;
  }
  if (want != candidate) {
    candidate = want;
    since = millis();
  } else if (millis() - since > 600) {  // held that way for a moment
    setRotation(want);
    candidate = -1;
  }
}

void poll() {
  static uint32_t lastOrient = 0, lastMove = 0;
  uint32_t now = millis();
  if (now - lastOrient >= 100) {
    lastOrient = now;
    updateOrientation();
  }
  if (Sensors::lastMovement() != lastMove) {  // picked up / carried
    lastMove = Sensors::lastMovement();
    wake();
  }
  const auto &cfg = Settings::get();
  uint8_t level = cfg.brightness;
  if (cfg.dimAfterS && now - lastActivity > cfg.dimAfterS * 1000UL && !Probe::pairingCode()[0]) level = 8;
  if (level != shownLevel) {
    Board::backlight(level);
    shownLevel = level;
  }
}

void push() { Board::push(canvas->getBuffer()); }
void wake() { lastActivity = millis(); }
bool dimmed() { return shownLevel < Settings::get().brightness; }

void dumpFrame() {
  Serial.setTxTimeoutMs(2000);  // a PC is listening: block rather than drop bytes
  Serial.printf("#FRAME %d %d %d\n", Board::W, Board::H, rotation);
  Serial.flush();
  const uint8_t *p = (const uint8_t *)canvas->getBuffer();
  size_t left = Board::W * Board::H * 2;
  while (left) {
    size_t n = min(left, (size_t)4096);
    size_t w = Serial.write(p, n);
    p += w;
    left -= w;
    if (!w) delay(1);
  }
  Serial.flush();
  Serial.println();
  Serial.println("#END");
  Serial.setTxTimeoutMs(0);
}

}  // namespace Display
