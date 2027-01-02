#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "../include/lights_page.h"

int main() {
  for (int n = 1; n <= 6; n++)
    for (int i = 0; i < n; i++) {
      Rect r = lightRect(i, n);
      assert(r.x >= 0 && r.x + r.w <= 320 && r.y >= EXIT_STRIP.h && r.y + r.h <= ALL_OFF.y);
      // Every pixel of a button is that button, so none overlap.
      for (int x = r.x; x < r.x + r.w; x++)
        for (int y = r.y; y < r.y + r.h; y++) assert(lightsHit(x, y, n) == i);
    }
  assert(lightsHit(160, 5, 2) == HIT_EXIT && lightsHit(160, 150, 2) == HIT_ALL_OFF && lightsHit(160, 80, 2) == HIT_NONE);

  LightState s;
  s.report(true, false, 1000);
  s.ask(true, 2000);
  s.report(true, false, 3000);
  assert(s.on);  // still on its way
  s.report(true, false, 7001);
  assert(!s.on && !s.waiting);  // it never happened
  s.ask(true, 8000);
  s.report(true, true, 8500);
  s.report(true, false, 9000);
  assert(!s.on);  // confirmed, then somebody else turned it off
  s.ask(true, 10000);
  s.refused();
  assert(!s.on);
  s.ask(true, 0xFFFFFF00u);
  s.report(true, false, 0x100);
  assert(s.on);  // millis() wrapped

  LightState l[NUM_LIGHTS];
  assert(lightsParse(R"({"configured":true,"lights":[{"id":"light.other","on":true,"ok":true},
    {"id":"light.office_floor_lamp_basic","on":true,"ok":true},{"id":"light.ceiling_light","on":false,"ok":false}]})", l, 1));
  assert(!l[0].known && l[1].known && l[1].on);
  assert(lightsParse(R"({"lights":[]})", l, 2) && !l[1].known);
  for (const char *bad : {"", "Not found", R"({"configured":true,"error":"Home Assistant: x"})"}) assert(!lightsParse(bad, l, 3));
  puts("lights tests pass");
}
