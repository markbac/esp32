/**
 * @file    remote.h
 * @brief   Pictures from LumaBoard's picture service, and taps back to it.
 *
 * @details Two tasks on core 0: one always waits for the next picture (the
 *          server answers as soon as the page changes), the other sends taps,
 *          so a tap never waits behind a picture. The UI loop is never held up.
 */
#pragma once

#include <Arduino.h>

#include "screen_rules.h"

namespace Remote {

/** @brief Allocate the picture buffers and start both tasks. */
bool begin(const char *server);

/** @brief Only ask for pictures while the screen shows them. */
void setActive(bool on);

/** @brief False when the server hasn't answered properly for a while. */
bool online();

/**
 * @brief  Hand the newest picture to @p draw, if it hasn't been drawn yet.
 * @param  again  Also hand over a picture that was drawn before.
 * @return True if @p draw was called.
 */
bool picture(bool again, void (*draw)(const uint8_t *jpg, size_t len));

/** @brief Queue a tap. Returns false if several are waiting already. */
bool tap(int x, int y);

/** @brief True once after the server said the last tap was for the panel's own Network tools. */
bool networkAsked();

/** @brief True when the server has sent different brightness and sleep rules since the last call. */
bool newRules(ScreenRules &out);

/** @brief Timings for /api/panel.json. */
struct Stats {
  uint32_t frames = 0;     ///< Pictures received.
  uint32_t lastBytes = 0;  ///< Size of the last one.
  uint32_t lastTapMs = 0;  ///< Last tap: from finger up to its picture received.
  uint32_t failures = 0;   ///< Requests that got no proper answer.
};
Stats stats();

}  // namespace Remote
