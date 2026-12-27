/**
 * @file page_lamp.cpp
 * @brief One office lamp: brightness, white and colour, and a second page with
 *        favourite effects for the floor lamp.
 *
 * Opened by holding the lamp's button on HOME. A slider follows the finger; the lamp
 * hears about it once, when the finger lifts, because the lamps are slow to answer.
 */
#include "app.h"
#include "desk.h"
#include "pages.h"
#include "printer_ui.h"
#include "ui.h"

using namespace Ui;
using Desk::LampAsk;
using Desk::LampLayout;
using Desk::LampState;
using Desk::Snapshot;
using Desk::Swatch;

namespace {

constexpr uint16_t LIT = PrinterUi::LIT, LIT_TEXT = PrinterUi::LIT_TEXT;
constexpr int BRIGHT_MIN = 1, BRIGHT_MAX = 100, KELVIN_STEP = 100;

enum class Slider : uint8_t { None, Bright, White };
Slider sliding = Slider::None;
int slidTo = 0;

bool hasEffects(const Snapshot &s) { return s.lampIndex == Desk::EFFECT_LAMP; }
bool usable(const Snapshot &s) { return !s.lost && s.lamp.known && s.lights[s.lampIndex].known; }

void enter() {
  sliding = Slider::None;
  Desk::setOpen(Desk::Open::Lamp);
}
void leave() { Desk::setOpen(Desk::Open::No); }

void button(const Desk::Rect &r, const char *label, uint16_t fill, uint16_t col) {
  canvas->fillRoundRect(r.x, r.y, r.w, r.h, 6, fill);
  textC(u8g2_font_helvB10_tr, col, r.x + r.w / 2, r.y + r.h / 2 + 5, label);
}

/** Back, the title, and the lamp's own switch (not on the effects page). */
void header(const Desk::Rect &back, const char *title) {
  button(back, "Back", SELECTED, WHITE);
  textC(u8g2_font_helvB12_tr, WHITE, CW / 2, back.y + 22, title);
}

void knob(const Desk::Rect &r, int x) {
  canvas->fillRoundRect(x - 4, r.y - 2, 8, r.h + 4, 4, WHITE);
  canvas->drawRoundRect(x - 5, r.y - 3, 10, r.h + 6, 5, BLACK);
}

/** Roughly how white light of f (0 = warmest, 1 = coolest) looks. */
uint16_t whiteTint(float f) {
  auto mix = [](float a, float b, float t) { return (uint8_t)(a + (b - a) * t); };
  if (f < 0.5f) return rgb(255, mix(150, 244, f * 2), mix(60, 229, f * 2));
  return rgb(mix(255, 170, f * 2 - 1), mix(244, 205, f * 2 - 1), mix(229, 255, f * 2 - 1));
}

void draw() {
  const Snapshot s = Desk::get();
  const LampState &p = s.lamp;
  const LampLayout l = Desk::lampLayout(CW, CH, hasEffects(s));
  const bool ok = usable(s), on = ok && s.lights[s.lampIndex].on;
  header(l.back, Desk::LIGHTS[s.lampIndex].name);
  button(l.power, on ? "On" : ok ? "Off" : "--", on ? LIT : PANEL, on ? LIT_TEXT : ok ? WHITE : MID);
  if (!ok) {
    textC(u8g2_font_helvR10_tr, GREY, CW / 2, CH / 2 + 4, s.lost ? "No answer from LumaBoard" : s.lights[s.lampIndex].offline ? "The lamp is offline" : "Asking the lamp...");
    return;
  }
  const uint16_t label = on ? WHITE : GREY;
  char b[24];

  if (p.canBright) {
    const Desk::Rect &r = l.bright;
    const int v = sliding == Slider::Bright ? slidTo : p.bright;
    text(u8g2_font_helvR10_tr, label, r.x + 2, r.y - 6, "Brightness");
    canvas->fillRoundRect(r.x, r.y, r.w, r.h, 7, PANEL);
    if (v) {
      const int x = Desk::slidePos(r, v, BRIGHT_MIN, BRIGHT_MAX);
      canvas->fillRoundRect(r.x, r.y, x - r.x, r.h, 7, on || sliding == Slider::Bright ? LIT : DARK);
      knob(r, x);
      snprintf(b, sizeof b, "%d%%", v);
      textR(u8g2_font_helvB10_tr, label, r.x + r.w - 2, r.y - 6, b);
    }
  }
  if (p.canWhite) {
    const Desk::Rect &r = l.white;
    const int v = sliding == Slider::White ? slidTo : p.isWhite() ? p.white : 0;
    text(u8g2_font_helvR10_tr, label, r.x + 2, r.y - 6, "White");
    for (int i = 0; i < r.w; i++) canvas->drawFastVLine(r.x + i, r.y, r.h, whiteTint((float)i / (r.w - 1)));
    if (v) {
      knob(r, Desk::slidePos(r, v, p.whiteMin, p.whiteMax));
      const float f = (float)(v - p.whiteMin) / (p.whiteMax - p.whiteMin);
      textR(u8g2_font_helvB10_tr, label, r.x + r.w - 2, r.y - 6, f < 0.33f ? "Warm" : f < 0.67f ? "Neutral" : "Cool");
    } else if (on) {
      char out[40];
      snprintf(b, sizeof b, "Now: %s", p.effect[0] ? p.effect : "colour");
      fit(u8g2_font_helvR08_tr, b, r.w - 60, out, sizeof out);
      textR(u8g2_font_helvR08_tr, GREY, r.x + r.w - 2, r.y - 6, out);
    }
  }
  if (p.canColour)
    for (int i = 0; i < Desk::NUM_SWATCHES; i++) {
      const Desk::Rect &r = l.swatch[i];
      const Swatch &c = Desk::SWATCHES[i];
      canvas->fillRoundRect(r.x, r.y, r.w, r.h, 7, rgb(c.r, c.g, c.b));
      if (on && p.sameColour(c)) {
        canvas->drawRoundRect(r.x, r.y, r.w, r.h, 7, WHITE);
        canvas->drawRoundRect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, 6, WHITE);
        canvas->drawRoundRect(r.x + 2, r.y + 2, r.w - 4, r.h - 4, 5, WHITE);
        canvas->drawRoundRect(r.x + 3, r.y + 3, r.w - 6, r.h - 6, 4, BLACK);
      }
    }
  if (l.effects.w) button(l.effects, "Effects", on && p.effect[0] ? ACCENT : SELECTED, on && p.effect[0] ? BLACK : WHITE);
}

void tap(int x, int y) {
  const Snapshot s = Desk::get();
  const LampLayout l = Desk::lampLayout(CW, CH, hasEffects(s));
  if (l.back.has(x, y)) return App::open(Pages::home);
  if (!usable(s)) return;
  if (l.power.has(x, y)) return Desk::tapLight(s.lampIndex);
  if (l.effects.has(x, y)) return App::open(Pages::effects);
  if (!s.lamp.canColour) return;
  for (int i = 0; i < Desk::NUM_SWATCHES; i++)
    if (l.swatch[i].has(x, y)) Desk::adjustLamp({LampAsk::Colour, (uint16_t)i});
}

void slide(int x, int) {
  const Snapshot s = Desk::get();
  const LampLayout l = Desk::lampLayout(CW, CH, hasEffects(s));
  if (sliding == Slider::Bright) slidTo = Desk::slideValue(l.bright, x, BRIGHT_MIN, BRIGHT_MAX, 1);
  if (sliding == Slider::White) slidTo = Desk::slideValue(l.white, x, s.lamp.whiteMin, s.lamp.whiteMax, KELVIN_STEP);
}

bool press(int x, int y) {
  const Snapshot s = Desk::get();
  const LampLayout l = Desk::lampLayout(CW, CH, hasEffects(s));
  sliding = Slider::None;
  if (!usable(s)) return false;
  if (s.lamp.canBright && l.bright.has(x, y)) sliding = Slider::Bright;
  if (s.lamp.canWhite && l.white.has(x, y)) sliding = Slider::White;
  slide(x, y);
  return sliding != Slider::None;
}

void release() {
  if (sliding == Slider::Bright) Desk::adjustLamp({LampAsk::Bright, (uint16_t)slidTo});
  if (sliding == Slider::White) Desk::adjustLamp({LampAsk::White, (uint16_t)slidTo});
  sliding = Slider::None;
}

// ---------------------------------------------------------------- effects
bool isActive(const Snapshot &s, int i) { return s.lights[s.lampIndex].on && !strcmp(s.lamp.effect, Desk::EFFECTS[i].name); }

void drawEffects() {
  const Snapshot s = Desk::get();
  const bool ok = usable(s);
  header(Desk::lampLayout(CW, CH, true).back, "Effects");
  for (int i = 0; i < Desk::NUM_EFFECTS; i++) {
    const Desk::EffectDef &e = Desk::EFFECTS[i];
    const Desk::Rect r = Desk::effectRect(i, CW, CH);
    const bool active = ok && isActive(s, i);
    const uint16_t tint = rgb(e.tint.r, e.tint.g, e.tint.b);
    canvas->fillRoundRect(r.x, r.y, r.w, r.h, 7, active ? tint : ok ? PANEL : BLACK);
    canvas->drawRoundRect(r.x, r.y, r.w, r.h, 7, active ? WHITE : DARK);
    if (!active) canvas->fillRoundRect(r.x + 5, r.y + 9, 4, r.h - 18, 2, ok ? tint : DARK);
    const bool light = e.tint.r * 3 + e.tint.g * 6 + e.tint.b > 1100;  // dark text on a bright button
    textC(u8g2_font_helvB10_tr, !ok ? MID : active && light ? BLACK : WHITE, r.x + r.w / 2 + (active ? 0 : 4), r.y + r.h / 2 + 5, e.label);
  }
}

/** Tapping the effect that is running goes back to plain white. */
void tapEffects(int x, int y) {
  if (Desk::lampLayout(CW, CH, true).back.has(x, y)) return App::open(Pages::lamp);
  const Snapshot s = Desk::get();
  if (!usable(s)) return;
  for (int i = 0; i < Desk::NUM_EFFECTS; i++)
    if (Desk::effectRect(i, CW, CH).has(x, y)) {
      if (isActive(s, i)) Desk::adjustLamp({LampAsk::White, (uint16_t)s.lamp.lastWhite});
      else Desk::adjustLamp({LampAsk::Effect, (uint16_t)i});
    }
}

bool fullscreen() { return true; }

}  // namespace

void Pages::showLamp(int i) {
  Desk::chooseLamp(i);
  App::open(Pages::lamp);
}

const Page Pages::lamp = {"LAMP", Ui::Icon::Home, enter, leave, draw, tap, nullptr, nullptr, nullptr, fullscreen,
                          nullptr, press, slide, release};
const Page Pages::effects = {"EFFECTS", Ui::Icon::Home, enter, leave, drawEffects, tapEffects, nullptr, nullptr, nullptr, fullscreen};
