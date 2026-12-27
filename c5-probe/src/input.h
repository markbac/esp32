/**
 * @file input.h
 * @brief Touch gestures: tap, hold, vertical drag and slide, in screen coordinates.
 *
 * The CST3530 reports native portrait pixels; this module maps them through
 * the current rotation, debounces, and turns them into taps (short, still)
 * and drags (moved more than 8 px). A page can take a finger the moment it lands,
 * for a slider: it then gets every move and the release, and no tap or drag. A touch on a dimmed screen only wakes it.
 */
#pragma once
#include <Arduino.h>

namespace Input {

/** Gesture callbacks (set once by the app). */
struct Handlers {
  void (*tap)(int x, int y);
  void (*drag)(int dy);  ///< finger moved by dy pixels since the last call (down = positive)
  bool (*hold)(int x, int y);   ///< still down after half a second; true = used, so no tap follows
  bool (*press)(int x, int y);  ///< finger landed; true = it belongs to a slider
  void (*slide)(int x, int y);  ///< that finger moved
  void (*release)();            ///< and was lifted
};

void begin(const Handlers &h);

/** Call from loop(); polls the touch controller every 20 ms. */
void poll();

/** True while a finger is on the screen (the app redraws faster). */
bool touching();

}  // namespace Input
