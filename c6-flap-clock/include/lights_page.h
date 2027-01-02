// The lights page without Arduino code: which lights, where the buttons are, and what
// each light should show while a change is on its way. test/test_lights.cpp runs on a PC.
#pragma once
#include <ArduinoJson.h>
#include <stdint.h>
#include <string.h>

struct LightDef {
  const char *id;  // must also be in LumaBoard's Settings > Lights, which allows at most 6
  const char *line1, *line2;
};
static const LightDef LIGHTS[] = {
    {"light.ceiling_light", "CEILING", ""},
    {"light.office_floor_lamp_basic", "FLOOR", "LAMP"},
};
static constexpr int NUM_LIGHTS = sizeof LIGHTS / sizeof LIGHTS[0];
static_assert(NUM_LIGHTS >= 1 && NUM_LIGHTS <= 6, "the page fits 1 to 6 lights");

struct Rect {
  int x, y, w, h;
  bool has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};
static constexpr Rect EXIT_STRIP = {0, 0, 320, 28}, ALL_OFF = {6, 134, 308, 34};

// Up to three buttons in a row, then a second row.
inline Rect lightRect(int i, int n) {
  int cols = n <= 3 ? n : 3, rows = (n + cols - 1) / cols, gap = 6;
  int w = (308 - gap * (cols - 1)) / cols, h = (98 - gap * (rows - 1)) / rows;
  return {6 + i % cols * (w + gap), 30 + i / cols * (h + gap), w, h};
}

enum : int { HIT_NONE = -1, HIT_EXIT = -2, HIT_ALL_OFF = -3 };
// What was tapped: a light's number, or one of the above.
inline int lightsHit(int x, int y, int n) {
  if (EXIT_STRIP.has(x, y)) return HIT_EXIT;
  if (ALL_OFF.has(x, y)) return HIT_ALL_OFF;
  for (int i = 0; i < n; i++)
    if (lightRect(i, n).has(x, y)) return i;
  return HIT_NONE;
}

// A tap shows at once. The light's real state takes a moment to come round, so it is
// ignored for a few seconds after a change; after that it always wins.
static constexpr uint32_t SETTLE_MS = 5000;
struct LightState {
  bool known = false, on = false, waiting = false;
  uint32_t askedMs = 0;
  void ask(bool want, uint32_t now) {
    on = want;
    waiting = true;
    askedMs = now;
  }
  void report(bool ok, bool isOn, uint32_t now) {
    known = ok;
    if (!ok) {
      waiting = false;
      return;
    }
    if (waiting && isOn != on && now - askedMs < SETTLE_MS) return;
    waiting = false;
    on = isOn;
  }
  void refused() {
    if (waiting) on = !on;
    waiting = false;
  }
};

// Reads LumaBoard's /api/lights. False if it isn't a list of lights.
inline bool lightsParse(const char *json, LightState (&out)[NUM_LIGHTS], uint32_t now) {
  JsonDocument doc;
  if (deserializeJson(doc, json) || !doc["lights"].is<JsonArray>()) return false;
  for (int i = 0; i < NUM_LIGHTS; i++) {
    bool ok = false, on = false;
    for (JsonObject l : doc["lights"].as<JsonArray>()) {
      if (strcmp(l["id"] | "", LIGHTS[i].id)) continue;
      ok = l["ok"] | false;
      on = l["on"] | false;
    }
    out[i].report(ok, on, now);
  }
  return true;
}
