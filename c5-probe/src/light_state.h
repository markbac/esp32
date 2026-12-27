/**
 * @file light_state.h
 * @brief A light button that answers at once, then follows the light. No Arduino code.
 */
#pragma once
#include <stdint.h>

namespace Desk {

/**
 * A tap shows at once. The light's real state takes a moment to come round, so
 * a different one is ignored for a few seconds after a change; then it wins.
 */
struct LightState {
  static constexpr uint32_t SETTLE_MS = 10000;
  bool known = false, on = false, waiting = false;
  bool offline = false;  ///< not known because the lamp is off the network
  uint32_t askedMs = 0;
  void ask(bool want, uint32_t now) {
    on = want;
    waiting = true;
    askedMs = now;
  }
  void report(bool ok, bool isOn, uint32_t now) {
    known = ok;
    if (ok && waiting && isOn != on && now - askedMs < SETTLE_MS) return;
    waiting = false;
    if (ok) on = isOn;
  }
  void refused() {
    if (waiting) on = !on;
    waiting = false;
  }
};

}  // namespace Desk
