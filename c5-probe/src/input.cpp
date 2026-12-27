/**
 * @file input.cpp
 * @brief Touch polling and gesture recognition.
 */
#include "input.h"

#include "board.h"
#include "display.h"
#include "ui.h"

namespace Input {

static Handlers handlers = {};
static bool down = false, dragging = false, swallow = false;
static bool sliding = false, held = false;
static constexpr uint32_t HOLD_MS = 500;
static int downX, downY, lastY;
static uint32_t downAt;

void begin(const Handlers &h) { handlers = h; }
bool touching() { return down; }

/** Native portrait pixels -> screen coordinates (inverse of the canvas rotation). */
static void toScreen(int nx, int ny, int &x, int &y) {
  const int NW = Board::W, NH = Board::H;
  switch (Ui::rotation) {
    case 1: x = ny, y = NW - 1 - nx; break;
    case 2: x = NW - 1 - nx, y = NH - 1 - ny; break;
    case 3: x = NH - 1 - ny, y = nx; break;
    default: x = nx, y = ny; break;
  }
}

void poll() {
  static uint32_t last = 0;
  if (millis() - last < 20) return;
  last = millis();
  int nx, ny, x = 0, y = 0;
  bool now = Board::touch(nx, ny);
  if (now) toScreen(nx, ny, x, y);
  if (now && !down) {
    down = true;
    dragging = false;
    downX = x, downY = lastY = y;
    downAt = millis();
    swallow = Display::dimmed();  // first touch on a dark screen just wakes it
    Display::wake();
    held = false;
    sliding = !swallow && handlers.press && handlers.press(x, y);
  } else if (now && down) {
    Display::wake();
    if (sliding) {
      if (handlers.slide) handlers.slide(x, y);
      return;
    }
    if (!dragging && abs(y - downY) > 8) dragging = true;
    if (!dragging && !swallow && !held && millis() - downAt >= HOLD_MS) {
      held = true;
      if (abs(x - downX) <= 12 && handlers.hold && handlers.hold(downX, downY)) swallow = true;
    }
    if (dragging && !swallow && handlers.drag) handlers.drag(y - lastY);
    lastY = y;
  } else if (!now && down) {
    down = false;
    if (sliding) {
      sliding = false;
      if (handlers.release) handlers.release();
      return;
    }
    if (!dragging && !swallow && millis() - downAt < 800 && handlers.tap) handlers.tap(downX, downY);
  }
}

}  // namespace Input
