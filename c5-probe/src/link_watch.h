/**
 * @file link_watch.h
 * @brief Notices Wi-Fi that looks joined but carries nothing.
 *
 * The C5's radio sometimes stops sending while still reporting "connected"
 * (sends fail with error 12). Only leaving and rejoining clears it. No Arduino
 * code here, so test/test_link.cpp can run on a PC.
 */
#pragma once
#include <stdint.h>

struct LinkWatch {
  static constexpr uint32_t QUIET_MS = 40000;       ///< silence before the first rejoin
  static constexpr uint32_t QUIET_MAX_MS = 320000;  ///< doubles after each rejoin that didn't help
  uint32_t lastOk = 0, wait = QUIET_MS;
  bool answers = false;  ///< the router has answered since start-up (some never answer pings)

  void heard(uint32_t now) {
    lastOk = now;
    wait = QUIET_MS;
    answers = true;
  }
  /** Call often. `busy`: not joined, or the radio is away scanning. True = rejoin now. */
  bool stuck(uint32_t now, bool busy) {
    if (busy || !answers) {
      lastOk = now;
      return false;
    }
    if (now - lastOk < wait) return false;
    lastOk = now;
    wait = wait * 2 > QUIET_MAX_MS ? QUIET_MAX_MS : wait * 2;
    return true;
  }
};
