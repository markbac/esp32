// Runs on the PC, from c5-probe:
//   g++ -std=c++17 -I".pio/libdeps/waveshare_c5_lcd28/ArduinoJson/src" test/test_lamp.cpp -o build/test_lamp && build/test_lamp
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include <string>
#include <vector>

#include "../src/lamp_data.h"
using namespace Desk;

static void apart(const std::vector<Rect> &all, int w, int h) {
  for (size_t i = 0; i < all.size(); i++) {
    const Rect &a = all[i];
    assert(a.x >= 0 && a.y >= 0 && a.x + a.w <= w && a.y + a.h <= h);
    assert(a.w >= 40 && a.h >= 28);
    for (size_t j = 0; j < i; j++) {
      const Rect &b = all[j];
      assert(a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y);
    }
  }
}

static std::string reply(const char *settings) {
  return std::string("{\"lights\":[{\"id\":\"light.other\",\"settings\":{\"brightness\":9}},{\"id\":\"light.x\",\"on\":true,\"ok\":true") +
         settings + "}]}";
}
#define CAN ",\"whiteRange\":[2000,9009],\"can\":{\"brightness\":true,\"white\":true,\"colour\":true,\"effect\":true}}"

int main() {
  for (int turn = 0; turn < 2; turn++) {
    const int w = turn ? 240 : 320, h = turn ? 320 : 240;
    for (bool eff : {false, true}) {
      LampLayout l = lampLayout(w, h, eff);
      std::vector<Rect> all = {l.back, l.power, l.bright, l.white};
      for (const Rect &s : l.swatch) all.push_back(s);
      if (eff) all.push_back(l.effects);
      else assert(!l.effects.has(l.effects.x, l.effects.y));
      apart(all, w, h);
    }
    std::vector<Rect> all = {lampLayout(w, h, true).back};
    for (int i = 0; i < NUM_EFFECTS; i++) all.push_back(effectRect(i, w, h));
    apart(all, w, h);
  }

  Rect r = {6, 0, 308, 30};
  assert(slideValue(r, -50, 1, 100, 1) == 1 && slideValue(r, 500, 1, 100, 1) == 100);
  assert(slideValue(r, 10, 1, 100, 1) == 1 && slideValue(r, 310, 1, 100, 1) == 100);
  assert(slideValue(r, 500, 2000, 9009, 100) <= 9009 && slideValue(r, 0, 2702, 6535, 100) == 2702);
  for (int v = 1; v <= 100; v++) assert(slideValue(r, slidePos(r, v, 1, 100), 1, 100, 1) == v);

  LampState s;
  const std::string white = reply(",\"settings\":{\"brightness\":50,\"white\":4405,\"rgb\":null,\"effect\":null" CAN);
  assert(parseLamp(white.c_str(), "light.x", s, 1000));
  assert(s.known && s.canBright && s.canWhite && s.canColour && s.bright == 50 && s.white == 4405 && s.whiteMax == 9009);
  assert(!parseLamp("oops", "light.x", s, 1000) && s.known);

  // A colour shows at once; the old state is ignored until the lamp comes round.
  s.ask({LampAsk::Colour, 1}, 2000);
  assert(s.sameColour(SWATCHES[1]) && !s.isWhite());
  parseLamp(white.c_str(), "light.x", s, 3000);
  assert(s.sameColour(SWATCHES[1]));
  const std::string orange = reply(",\"settings\":{\"brightness\":50,\"white\":null,\"rgb\":[255,100,0],\"effect\":null" CAN);
  parseLamp(orange.c_str(), "light.x", s, 4000);
  assert(!s.waiting && s.sameColour(SWATCHES[1]) && s.lastWhite == 4405);
  parseLamp(white.c_str(), "light.x", s, 4500);
  assert(s.isWhite());  // confirmed, then changed by somebody else

  // Never came round: the lamp's own state wins in the end.
  s.ask({LampAsk::Bright, 90}, 5000);
  parseLamp(white.c_str(), "light.x", s, 14999);
  assert(s.bright == 90);
  parseLamp(white.c_str(), "light.x", s, 15000);
  assert(s.bright == 50);
  s.ask({LampAsk::Bright, 90}, 16000);
  s.refused();
  parseLamp(white.c_str(), "light.x", s, 16100);
  assert(s.bright == 50);

  // Two quick changes: the reply with only the second must not undo the first.
  s.ask({LampAsk::White, 3000}, 17000);
  s.ask({LampAsk::Bright, 20}, 17100);
  parseLamp(reply(",\"settings\":{\"brightness\":20,\"white\":4405,\"rgb\":null,\"effect\":null" CAN).c_str(), "light.x", s, 17500);
  assert(s.white == 3000 && s.bright == 20);
  parseLamp(reply(",\"settings\":{\"brightness\":20,\"white\":3003,\"rgb\":null,\"effect\":null" CAN).c_str(), "light.x", s, 18000);
  assert(!s.waiting);
  parseLamp(white.c_str(), "light.x", s, 19000);

  // During an effect the lamp still reports the colour before it.
  s.ask({LampAsk::Effect, 3}, 20000);
  assert(!strcmp(s.effect, "Aurora") && !s.isWhite());
  const std::string aurora = reply(",\"settings\":{\"brightness\":50,\"white\":null,\"rgb\":[255,100,0],\"effect\":\"Aurora\"" CAN);
  parseLamp(aurora.c_str(), "light.x", s, 21000);
  assert(!s.waiting && !s.sameColour(SWATCHES[1]));
  s.ask({LampAsk::White, (uint16_t)s.lastWhite}, 22000);
  assert(s.isWhite() && s.white == 4405);
  parseLamp(reply(",\"settings\":{\"brightness\":50,\"white\":4448,\"rgb\":null,\"effect\":null" CAN).c_str(), "light.x", s, 23000);
  assert(!s.waiting && s.lastWhite == 4405);

  // Off: brightness isn't reported, the last one is kept.
  s = LampState();
  parseLamp(white.c_str(), "light.x", s, 1);
  parseLamp(reply(",\"settings\":{\"brightness\":null,\"white\":null,\"rgb\":null,\"effect\":null" CAN).c_str(), "light.x", s, 2);
  assert(s.known && s.bright == 50 && !s.white && s.lastWhite == 4405);
  parseLamp(reply("").c_str(), "light.x", s, 3);  // no answer from the lamp
  assert(!s.known);
  for (const EffectDef &e : EFFECTS) assert(strlen(e.name) < sizeof s.effect);
  puts("lamp: ok");
}
