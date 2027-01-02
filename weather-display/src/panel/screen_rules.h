/**
 * @file    screen_rules.h
 * @brief   How bright the screen should be at a given minute of the day.
 *
 * @details The server sends the rules with every picture, as
 *          "day,night,dim from,dim to,sleep,sleep from,sleep to" (X-Screen). Brightness is 0-255, times are
 *          minutes after midnight, -1 = no dimming. The panel applies them itself, so they hold while the
 *          server is away. No Arduino code here, so that test/host/screen_rules_test.cpp can run on a PC.
 */
#pragma once

#include <cstdio>

struct ScreenRules {
  int day = 200, night = 60;
  int dimFrom = -1, dimTo = -1;
  int sleep = 0, sleepFrom = 1380, sleepTo = 420;
};

/** @brief Read the header. False, leaving @p out as it was, unless everything in it makes sense. */
inline bool parseScreenRules(const char *s, ScreenRules &out) {
  ScreenRules r;
  char extra;
  if (sscanf(s, "%d,%d,%d,%d,%d,%d,%d%c", &r.day, &r.night, &r.dimFrom, &r.dimTo, &r.sleep, &r.sleepFrom, &r.sleepTo, &extra) != 7) return false;
  const auto minute = [](int m) { return m >= 0 && m < 1440; };
  // 5 at least: a screen that is black by day looks broken, and can't be put right on the panel.
  if (r.day < 5 || r.day > 255 || r.night < 5 || r.night > 255 || (r.sleep != 0 && r.sleep != 1)) return false;
  if (!minute(r.sleepFrom) || !minute(r.sleepTo)) return false;
  if ((r.dimFrom != -1 || r.dimTo != -1) && (!minute(r.dimFrom) || !minute(r.dimTo))) return false;
  out = r;
  return true;
}

/** @brief True from @p from until just before @p to, also across midnight. Never if they are equal. */
inline bool withinMinutes(int m, int from, int to) {
  if (from < 0 || to < 0 || from == to) return false;
  return from < to ? m >= from && m < to : m >= from || m < to;
}

/** @brief Backlight for minute @p m (-1 = the time isn't known yet); 0 = asleep. @p woken: touched during sleep. */
inline int screenLevel(const ScreenRules &r, int m, bool woken) {
  if (m < 0) return r.day;
  if (r.sleep && !woken && withinMinutes(m, r.sleepFrom, r.sleepTo)) return 0;
  return withinMinutes(m, r.dimFrom, r.dimTo) ? r.night : r.day;
}
