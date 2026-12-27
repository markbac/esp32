// Runs on the PC, from c5-probe:
//   g++ -std=c++17 -I".pio/libdeps/waveshare_c5_lcd28/ArduinoJson/src" test/test_desk.cpp -o build/test_desk && build/test_desk
#undef NDEBUG
#include <assert.h>
#include <stdio.h>

#include "../src/desk_data.h"
using namespace Desk;

static void layouts(int w, int h) {
  Layout l = layout(w, h);
  const Rect *all[] = {&l.light[0], &l.light[1], &l.light[2], &l.allOff, &l.alert, &l.tools};
  const int want[] = {0, 1, 2, HIT_ALL_OFF, HIT_ALERT, HIT_TOOLS};
  for (int i = 0; i < 6; i++) {
    const Rect &r = *all[i];
    assert(r.x >= 0 && r.y >= l.barH && r.x + r.w <= w && r.y + r.h <= h);
    assert(r.h >= 34 && r.w >= 60);  // big enough for a finger
    // Every pixel of a button is that button, so none overlap.
    for (int x = r.x; x < r.x + r.w; x++)
      for (int y = r.y; y < r.y + r.h; y++) assert(hit(l, x, y) == want[i]);
  }
  assert(hit(l, w / 2, 5) == HIT_NONE);
  assert(hit(l, l.light[0].x + 5, l.light[0].y + l.light[0].h + 1) == HIT_NONE);  // the gap
}

int main() {
  layouts(320, 240);
  layouts(240, 320);

  LightState s;
  s.ask(true, 500);
  s.report(true, false, 1000);
  assert(s.on);  // still on its way
  s.report(true, false, 10501);
  assert(!s.on && !s.waiting);  // it never happened
  s.ask(true, 12000);
  s.report(true, true, 12500);
  s.report(true, false, 13000);
  assert(!s.on);  // confirmed, then somebody else turned it off
  s.ask(true, 14000);
  s.refused();
  assert(!s.on);
  s.ask(true, 0xFFFFFF00u);  // the millisecond counter wraps after 49 days
  s.report(true, false, 0x00000100u);
  assert(s.on);
  s.report(false, false, 0x00000200u);
  assert(!s.known);

  LightState l[NUM_LIGHTS];
  Room r;
  assert(parse("{\"configured\":true,\"lights\":[{\"id\":\"light.table_lamp\",\"on\":true,\"ok\":true},"
               "{\"id\":\"light.ceiling_light\",\"on\":false,\"ok\":false},{\"id\":\"light.other\",\"on\":true,\"ok\":true}],"
               "\"room\":{\"tempC\":17.8,\"rh\":58.1,\"ageS\":300}}", l, r, 1000));
  assert(!l[0].known && !l[1].known && l[2].known && l[2].on);
  assert(r.hasTemp && r.hasRh && r.tempC > 17.7f && r.tempC < 17.9f);
  assert(!r.old(1000) && !r.old(1000 + 1500 * 1000u) && r.old(1000 + 1501 * 1000u));  // 30 minutes in all

  // A lights-only reply leaves the reading alone; null clears it; unknown age counts as old.
  assert(parse("{\"lights\":[]}", l, r, 2000) && r.hasTemp && !l[2].known);
  assert(parse("{\"lights\":[],\"room\":{\"tempC\":17.8,\"rh\":null,\"ageS\":null}}", l, r, 2000));
  assert(r.hasTemp && !r.hasRh && r.old(2000));
  assert(parse("{\"lights\":[],\"room\":{\"tempC\":null,\"rh\":null,\"ageS\":null}}", l, r, 2000) && !r.hasTemp);

  // Errors and rubbish change nothing.
  l[0].known = true;
  assert(!parse("{\"configured\":true,\"error\":\"Home Assistant: down\"}", l, r, 3000));
  assert(!parse("<html>", l, r, 3000) && !parse("", l, r, 3000) && l[0].known);

  // One lost ping isn't an outage.
  Pings p;
  assert(p.state(true) == Link::Checking && p.state(false) == Link::NoWifi);
  p.add(6, 12);
  assert(p.state(true) == Link::Online && p.routerMs == 6);
  p.add(-1, -1), p.add(-1, -1);
  assert(p.state(true) == Link::Online);
  p.add(-1, -1);
  assert(p.state(true) == Link::NoRouter);
  p.add(5, -1);
  assert(p.state(true) == Link::NoInternet);
  p.add(5, 20);
  assert(p.state(true) == Link::Online);
  p.add(-1, 20), p.add(-1, 20), p.add(-1, 20);
  assert(p.state(true) == Link::Online);  // the internet answers, so the router works
  puts("desk: all passed");
}
