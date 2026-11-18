/**
 * @file input.h
 * @brief Touch gestures: tap and vertical drag, in screen coordinates.
 *
 * The CST3530 reports native portrait pixels; this module maps them through
 * the current rotation, debounces, and turns them into taps (short, still)
 * and drags (moved more than 8 px). A touch on a dimmed screen only wakes it.
 */
#pragma once
#include <Arduino.h>

namespace Input {

/** Gesture callbacks (set once by the app). */
struct Handlers {
  void (*tap)(int x, int y);
  void (*drag)(int dy);  ///< finger moved by dy pixels since the last call (down = positive)
};

void begin(const Handlers &h);

/** Call from loop(); polls the touch controller every 20 ms. */
void poll();

/** True while a finger is on the screen (the app redraws faster). */
bool touching();

}  // namespace Input
