/**
 * @file desk_data.h
 * @brief The HOME page without hardware: where things are, what lights and readings mean.
 *
 * No Arduino code, so test/test_desk.cpp runs on a PC.
 */
#pragma once
#include <ArduinoJson.h>
#include <stdint.h>
#include <string.h>

namespace Desk {

struct LightDef {
  const char *id;  ///< must also be in LumaBoard's lights.entities
  const char *name;
};
static constexpr int NUM_LIGHTS = 3;
static const LightDef LIGHTS[NUM_LIGHTS] = {
    {"light.ceiling_light", "Ceiling"},
    {"light.office_floor_lamp_basic", "Floor lamp"},
    {"light.table_lamp", "Office lamp"},
};

// ---------------------------------------------------------------- layout
struct Rect {
  int x, y, w, h;
  bool has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};
struct Layout {
  int barH;  ///< top bar: network, temperature, clock
  Rect light[NUM_LIGHTS], allOff, alert, tools;
};
enum : int { HIT_NONE = -1, HIT_ALL_OFF = -2, HIT_ALERT = -3, HIT_TOOLS = -4 };

/** Landscape: a 2 x 2 grid of buttons. Portrait: the same four stacked. */
inline Layout layout(int w, int h) {
  const bool wide = w > h;
  const int m = 6, gap = 6, foot = 36;
  Layout l;
  l.barH = wide ? 30 : 50;
  const int cols = wide ? 2 : 1, rows = wide ? 2 : 4;
  const int top = l.barH, bottom = h - m - foot - gap;
  const int bw = (w - 2 * m - gap * (cols - 1)) / cols, bh = (bottom - top - gap * (rows - 1)) / rows;
  auto cell = [&](int i) { return Rect{m + i % cols * (bw + gap), top + i / cols * (bh + gap), bw, bh}; };
  for (int i = 0; i < NUM_LIGHTS; i++) l.light[i] = cell(i);
  l.allOff = cell(NUM_LIGHTS);
  const int tw = 84;
  l.alert = {m, h - m - foot, w - 2 * m - gap - tw, foot};
  l.tools = {w - m - tw, h - m - foot, tw, foot};
  return l;
}

/** What was tapped: a light's number, or one of HIT_*. */
inline int hit(const Layout &l, int x, int y) {
  for (int i = 0; i < NUM_LIGHTS; i++)
    if (l.light[i].has(x, y)) return i;
  if (l.allOff.has(x, y)) return HIT_ALL_OFF;
  if (l.alert.has(x, y)) return HIT_ALERT;
  if (l.tools.has(x, y)) return HIT_TOOLS;
  return HIT_NONE;
}

// ---------------------------------------------------------------- lights
/**
 * A tap shows at once. The light's real state takes a moment to come round, so
 * a different one is ignored for a few seconds after a change; then it wins.
 */
struct LightState {
  static constexpr uint32_t SETTLE_MS = 10000;
  bool known = false, on = false, waiting = false;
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

// ---------------------------------------------------------------- room
struct Room {
  static constexpr uint32_t OLD_S = 30 * 60;
  bool hasTemp = false, hasRh = false, hasAge = false;
  float tempC = 0, rh = 0;
  uint32_t ageS = 0, atMs = 0;  ///< age when the reply came, and when that was
  /** Too old to pass as the temperature now. */
  bool old(uint32_t now) const { return !hasAge || ageS + (now - atMs) / 1000 > OLD_S; }
};

/** Reads LumaBoard's /api/lights (with or without ?room=1). False, changing nothing, if it isn't a list of lights. */
inline bool parse(const char *json, LightState (&lights)[NUM_LIGHTS], Room &room, uint32_t now) {
  JsonDocument doc;
  if (deserializeJson(doc, json) || !doc["lights"].is<JsonArray>()) return false;
  for (int i = 0; i < NUM_LIGHTS; i++) {
    bool ok = false, on = false;
    for (JsonObject l : doc["lights"].as<JsonArray>()) {
      if (strcmp(l["id"] | "", LIGHTS[i].id)) continue;
      ok = l["ok"] | false;
      on = l["on"] | false;
    }
    lights[i].report(ok, on, now);
  }
  if (doc["room"].is<JsonObject>()) {
    JsonObject r = doc["room"];
    room.hasTemp = r["tempC"].is<float>();
    room.hasRh = r["rh"].is<float>();
    room.hasAge = r["ageS"].is<uint32_t>();
    room.tempC = r["tempC"] | 0.0f;
    room.rh = r["rh"] | 0.0f;
    room.ageS = r["ageS"] | 0u;
    room.atMs = now;
  }
  return true;
}

// ---------------------------------------------------------------- network
enum class Link : uint8_t { NoWifi, Checking, NoRouter, NoInternet, Online };

/** Ping results. The radio is shared, so only three losses in a row count. */
struct Pings {
  static constexpr int LOST = 3;
  int routerMs = -1;
  int routerLost = 0, internetLost = 0;
  bool any = false;
  /** Round-trip times in ms, -1 = no answer. */
  void add(int router, int internet) {
    any = true;
    if (router >= 0) routerMs = router, routerLost = 0;
    else routerLost++;
    if (internet >= 0) internetLost = 0;
    else internetLost++;
  }
  Link state(bool wifi) const {
    if (!wifi) return Link::NoWifi;
    if (!any) return Link::Checking;
    if (internetLost < LOST) return Link::Online;
    return routerLost >= LOST ? Link::NoRouter : Link::NoInternet;
  }
};

}  // namespace Desk
