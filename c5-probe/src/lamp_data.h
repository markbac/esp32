/**
 * @file lamp_data.h
 * @brief One lamp's brightness, white, colour and effect, and where its two pages put things. No Arduino code.
 */
#pragma once
#include <math.h>

#include "desk_data.h"

namespace Desk {

struct Swatch {
  uint8_t r, g, b;
};
static constexpr int NUM_SWATCHES = 8;
static const Swatch SWATCHES[NUM_SWATCHES] = {{255, 0, 0},   {255, 100, 0}, {255, 200, 0}, {0, 255, 0},
                                              {0, 255, 255}, {0, 0, 255},   {140, 0, 255}, {255, 0, 130}};

/** Favourites among the lamp's own effects; the names must be the lamp's. */
struct EffectDef {
  const char *name;   ///< as Home Assistant lists it
  const char *label;  ///< on the button
  Swatch tint;        ///< the button's marker
};
static constexpr int EFFECT_LAMP = 1, NUM_EFFECTS = 12;  ///< only the floor lamp has an effects page
static const EffectDef EFFECTS[NUM_EFFECTS] = {
    {"Fire", "Fire", {255, 80, 0}},        {"Sunset", "Sunset", {255, 130, 60}},
    {"Twilight", "Twilight", {150, 90, 220}}, {"Aurora", "Aurora", {0, 230, 150}},
    {"Deep sea", "Deep sea", {0, 90, 255}},   {"Forest", "Forest", {40, 180, 40}},
    {"Rainbow", "Rainbow", {255, 220, 0}},    {"Cyberpunk", "Cyberpunk", {255, 0, 200}},
    {"Party", "Party", {255, 40, 90}},        {"Movie", "Movie", {120, 130, 255}},
    {"Study", "Study", {255, 245, 220}},      {"Music: Dynamic", "Music", {0, 220, 255}},
};

/** What can be asked of a lamp. */
struct LampAsk {
  enum Kind : uint8_t { Bright, White, Colour, Effect } kind;
  uint16_t value;  ///< %, kelvin, or the number of a swatch or effect
};

/** Like LightState: a change shows at once, and the lamp gets a few seconds to come round to it. */
struct LampState {
  static constexpr int SAME_K = 150;  ///< LumaBoard may send a shade off when an effect ends
  bool known = false, canBright = false, canWhite = false, canColour = false;
  int whiteMin = 2000, whiteMax = 6500;
  int bright = 0;  ///< %, 0 = not known. The last one is kept while the lamp is off
  int white = 0;   ///< kelvin, 0 = it isn't white
  int lastWhite = 4000;  ///< to go back to after an effect
  bool hasColour = false;
  Swatch colour = {0, 0, 0};
  char effect[28] = "";
  bool waiting = false;
  uint32_t askedMs = 0;

  bool sameColour(const Swatch &s) const {
    auto near = [](int a, int b) { return abs(a - b) <= 12; };
    return hasColour && !effect[0] && near(colour.r, s.r) && near(colour.g, s.g) && near(colour.b, s.b);
  }
  bool isWhite() const { return white && !effect[0]; }

  void ask(const LampAsk &a, uint32_t now) {
    if (a.kind == LampAsk::Bright) {
      bright = a.value;
    } else {
      effect[0] = 0;
      if (a.kind == LampAsk::White) white = lastWhite = a.value, hasColour = false;
      if (a.kind == LampAsk::Colour) white = 0, hasColour = true, colour = SWATCHES[a.value];
      if (a.kind == LampAsk::Effect) snprintf(effect, sizeof effect, "%s", EFFECTS[a.value].name);
    }
    waiting = true;
    askedMs = now;
  }
  /** The lamp now reports all that is shown, so two quick changes both have to arrive. */
  bool matches(const LampState &n) const {
    if (bright && abs(n.bright - bright) > 2) return false;
    if (effect[0]) return !strcmp(n.effect, effect);
    if (white) return n.isWhite() && abs(n.white - white) <= SAME_K;
    return !hasColour || n.sameColour(colour);
  }
  void report(const LampState &n, uint32_t now) {
    if (waiting && n.known && !matches(n) && now - askedMs < LightState::SETTLE_MS) return;
    const int b = bright, w = lastWhite;
    *this = n;
    if (!bright) bright = b;
    lastWhite = white && abs(white - w) > SAME_K ? white : w;  // so it can't creep
  }
  void refused() { waiting = false; }  // the next reply puts it right
};

/** Reads the settings of light `id` from /api/lights?detail=id. False, changing nothing, if it isn't a list of lights. */
inline bool parseLamp(const char *json, const char *id, LampState &lamp, uint32_t now) {
  JsonDocument doc;
  if (deserializeJson(doc, json) || !doc["lights"].is<JsonArray>()) return false;
  LampState n;
  for (JsonObject l : doc["lights"].as<JsonArray>()) {
    if (strcmp(l["id"] | "", id) || !l["settings"].is<JsonObject>()) continue;
    JsonObject s = l["settings"], can = s["can"];
    n.known = true;
    n.canBright = can["brightness"] | false;
    n.canWhite = can["white"] | false;
    n.canColour = can["colour"] | false;
    n.bright = s["brightness"] | 0;
    n.white = s["white"] | 0;
    n.whiteMin = s["whiteRange"][0] | 2000;
    n.whiteMax = s["whiteRange"][1] | 6500;
    if (n.whiteMax <= n.whiteMin) n.canWhite = false;
    if (s["rgb"].is<JsonArray>()) {
      n.hasColour = true;
      n.colour = {s["rgb"][0] | (uint8_t)0, s["rgb"][1] | (uint8_t)0, s["rgb"][2] | (uint8_t)0};
    }
    snprintf(n.effect, sizeof n.effect, "%s", s["effect"] | "");
  }
  lamp.report(n, now);
  return true;
}

// ---------------------------------------------------------------- sliders
/** Where a finger at x puts a slider running from lo to hi, rounded to step. The ends are easy to reach. */
inline int slideValue(const Rect &r, int x, int lo, int hi, int step) {
  constexpr int END = 8;
  float f = (float)(x - r.x - END) / (r.w - 2 * END);
  f = f < 0 ? 0 : f > 1 ? 1 : f;
  int v = (int)lroundf((lo + f * (hi - lo)) / step) * step;
  return v < lo ? lo : v > hi ? hi : v;
}
inline int slidePos(const Rect &r, int v, int lo, int hi) {
  constexpr int END = 8;
  v = v < lo ? lo : v > hi ? hi : v;
  return r.x + END + (int)lroundf((float)(v - lo) / (hi - lo) * (r.w - 2 * END));
}

// ---------------------------------------------------------------- layout
struct LampLayout {
  Rect back, power, bright, white, swatch[NUM_SWATCHES], effects;  ///< effects: w = 0 for a lamp without that page
};
inline LampLayout lampLayout(int w, int h, bool withEffects) {
  const bool wide = w > h;
  const int m = 6, gap = 6;
  LampLayout l;
  l.back = {m, 4, 62, 34};
  l.power = {w - m - 62, 4, 62, 34};
  l.bright = {m, wide ? 60 : 64, w - 2 * m, 30};
  l.white = {m, wide ? 112 : 124, w - 2 * m, 30};
  const int top = wide ? 154 : 172, effW = withEffects && wide ? 74 : 0, effH = withEffects && !wide ? 40 : 0;
  const int areaW = w - 2 * m - (effW ? effW + gap : 0), areaH = h - m - top - (effH ? effH + gap : 0);
  const int sw = (areaW - 3 * gap) / 4, sh = (areaH - gap) / 2;
  for (int i = 0; i < NUM_SWATCHES; i++) l.swatch[i] = {m + i % 4 * (sw + gap), top + i / 4 * (sh + gap), sw, sh};
  l.effects = {0, 0, 0, 0};
  if (effW) l.effects = {w - m - effW, top, effW, h - m - top};
  if (effH) l.effects = {m, h - m - effH, w - 2 * m, effH};
  return l;
}
inline Rect effectRect(int i, int w, int h) {
  const int cols = w > h ? 3 : 2, rows = NUM_EFFECTS / cols, m = 6, gap = 6, top = 46;
  const int bw = (w - 2 * m - gap * (cols - 1)) / cols, bh = (h - m - top - gap * (rows - 1)) / rows;
  return {m + i % cols * (bw + gap), top + i / cols * (bh + gap), bw, bh};
}

}  // namespace Desk
