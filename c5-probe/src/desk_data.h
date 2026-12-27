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

#include "light_state.h"

namespace Desk {

struct LightDef {
  const char *id;  ///< must also be in LumaBoard's lights.entities
  const char *name;
  const char *brief;  ///< for the narrow buttons beside a print
};
static constexpr int NUM_LIGHTS = 3;
static const LightDef LIGHTS[NUM_LIGHTS] = {
    {"light.ceiling_light", "Ceiling", "Ceiling"},
    {"light.office_floor_lamp_basic", "Floor lamp", "Floor"},
    {"light.table_lamp_2", "Table lamp 2", "Lamp 2"},
};

// ---------------------------------------------------------------- layout
struct Rect {
  int x, y, w, h;
  bool has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};
struct Layout {
  int barH;  ///< top bar: network, temperature, clock
  Rect light[NUM_LIGHTS], allOff, alert, tools;
  Rect printer;  ///< the panel during a job, the P1S button otherwise; w = 0 without a printer
  bool brief;    ///< narrow light buttons
};
enum : int { HIT_NONE = -1, HIT_ALL_OFF = -2, HIT_ALERT = -3, HIT_TOOLS = -4, HIT_PRINTER = -5 };
enum class Show : uint8_t { NoPrinter, Button, Panel };

/**
 * Landscape: a 2 x 2 grid of buttons; portrait: the same four stacked. The printer's
 * panel takes the top, leaving one row in landscape and 2 x 2 in portrait.
 */
inline Layout layout(int w, int h, Show show = Show::NoPrinter) {
  const bool wide = w > h, panel = show == Show::Panel;
  const int m = 6, gap = 6, foot = 36, panelH = 82;
  Layout l;
  l.barH = wide ? 30 : 50;
  l.brief = panel && wide;
  const int cols = panel ? (wide ? 4 : 2) : (wide ? 2 : 1), rows = (NUM_LIGHTS + 1) / cols;
  const int top = l.barH + (panel ? panelH + gap : 0), bottom = h - m - foot - gap;
  const int bw = (w - 2 * m - gap * (cols - 1)) / cols, bh = (bottom - top - gap * (rows - 1)) / rows;
  auto cell = [&](int i) { return Rect{m + i % cols * (bw + gap), top + i / cols * (bh + gap), bw, bh}; };
  for (int i = 0; i < NUM_LIGHTS; i++) l.light[i] = cell(i);
  l.allOff = cell(NUM_LIGHTS);
  const int fy = h - m - foot, bothW = 62, tw = show == Show::Button ? bothW : 84;
  l.tools = {w - m - tw, fy, tw, foot};
  l.printer = {0, 0, 0, 0};
  if (panel) l.printer = {m, l.barH, w - 2 * m, panelH};
  if (show == Show::Button) l.printer = {l.tools.x - gap - bothW, fy, bothW, foot};
  const int alertEnd = show == Show::Button ? l.printer.x : l.tools.x;
  l.alert = {m, fy, alertEnd - gap - m, foot};
  return l;
}

/** What was tapped: a light's number, or one of HIT_*. */
inline int hit(const Layout &l, int x, int y) {
  for (int i = 0; i < NUM_LIGHTS; i++)
    if (l.light[i].has(x, y)) return i;
  if (l.allOff.has(x, y)) return HIT_ALL_OFF;
  if (l.printer.has(x, y)) return HIT_PRINTER;
  if (l.alert.has(x, y)) return HIT_ALERT;
  if (l.tools.has(x, y)) return HIT_TOOLS;
  return HIT_NONE;
}

/** The printer page's two buttons along the bottom. */
inline Rect printerLightButton(int w, int h) { return {6, h - 42, (w - 18) / 2, 36}; }
inline Rect printerHomeButton(int w, int h) { return {12 + (w - 18) / 2, h - 42, (w - 18) / 2, 36}; }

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
    bool ok = false, on = false, offline = false;
    for (JsonObject l : doc["lights"].as<JsonArray>()) {
      if (strcmp(l["id"] | "", LIGHTS[i].id)) continue;
      ok = l["ok"] | false;
      on = l["on"] | false;
      offline = l["offline"] | false;
    }
    lights[i].offline = offline;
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
