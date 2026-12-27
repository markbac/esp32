// Runs on the PC, from c5-probe:
//   g++ -std=c++17 -I".pio/libdeps/waveshare_c5_lcd28/ArduinoJson/src" test/test_desk.cpp -o build/test_desk && build/test_desk
#undef NDEBUG
#include <assert.h>
#include <stdio.h>

#include "../src/desk_data.h"
#include "../src/printer_data.h"
using namespace Desk;

static void layouts(int w, int h, Show show) {
  Layout l = layout(w, h, show);
  const Rect *all[] = {&l.light[0], &l.light[1], &l.light[2], &l.allOff, &l.alert, &l.tools, &l.printer};
  const int want[] = {0, 1, 2, HIT_ALL_OFF, HIT_ALERT, HIT_TOOLS, HIT_PRINTER};
  for (int i = 0; i < (show == Show::NoPrinter ? 6 : 7); i++) {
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
  for (Show s : {Show::NoPrinter, Show::Button, Show::Panel}) layouts(320, 240, s), layouts(240, 320, s);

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
  assert(parse("{\"configured\":true,\"lights\":[{\"id\":\"light.table_lamp_2\",\"on\":true,\"ok\":true},"
               "{\"id\":\"light.ceiling_light\",\"on\":false,\"ok\":false,\"offline\":true},{\"id\":\"light.other\",\"on\":true,\"ok\":true}],"
               "\"room\":{\"tempC\":17.8,\"rh\":58.1,\"ageS\":300}}", l, r, 1000));
  assert(!l[0].known && !l[1].known && l[2].known && l[2].on);
  assert(l[0].offline && !l[1].offline && !l[2].offline);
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
  // The printer
  const uint32_t T = 1798379000;
  Printer pr;
  assert(!pr.onHome(T));
  assert(parsePrinter("{\"configured\":true,\"found\":false}", pr, 0) && !pr.onHome(T));
  assert(parsePrinter("{\"configured\":true,\"found\":true,\"state\":\"printing\",\"attention\":false,"
                      "\"name\":\"Caf\u00c3\u00a9 clip\",\"progress\":42,\"minsLeft\":78,\"doneAt\":1798383680,"
                      "\"layer\":84,\"layers\":210,\"nozzle\":220,\"nozzleTarget\":220,\"bed\":55,\"bedTarget\":null,"
                      "\"speed\":\"Standard\",\"trays\":[{\"type\":\"PLA\",\"color\":\"#D04040\",\"active\":true,\"empty\":false},"
                      "{\"type\":\"\",\"color\":\"\",\"active\":false,\"empty\":true}],\"light\":{\"on\":true,\"ok\":true}}", pr, 1000));
  assert(pr.onHome(T) && pr.onHome(0) && pr.active() && pr.progress == 42 && pr.layers == 210 && pr.bedTarget == -1);
  assert(!strcmp(pr.name, "Caf clip") && pr.nTrays == 2 && pr.trays[0].r == 0xD0 && pr.trays[0].hasColour && !pr.trays[1].hasColour);
  assert(pr.light.known && pr.light.on);
  // Errors keep the last details.
  assert(!parsePrinter("{\"configured\":true,\"error\":\"down\"}", pr, 0) && !parsePrinter("", pr, 0) && !parsePrinter("[]", pr, 0));
  assert(pr.progress == 42);
  // Finished: an hour on HOME, or until tapped; a new job shows again.
  char done[160];
  snprintf(done, sizeof done, "{\"configured\":true,\"found\":true,\"state\":\"finished\",\"doneAt\":%u}", T - 60);
  assert(parsePrinter(done, pr, 0) && pr.onHome(T) && !pr.onHome(T + 3600) && !pr.onHome(0) && pr.progress == -1);
  pr.dismissed = true;
  assert(parsePrinter(done, pr, 0) && !pr.onHome(T));
  assert(parsePrinter("{\"configured\":true,\"found\":true,\"state\":\"preparing\"}", pr, 0) && pr.onHome(T));
  assert(parsePrinter(done, pr, 0) && pr.onHome(T));
  // Anything new from the printer counts as off, not as a job.
  assert(parsePrinter("{\"configured\":true,\"found\":true,\"state\":\"dancing\"}", pr, 0) && !pr.onHome(T));
  // Not set up any more: gone.
  assert(parsePrinter("{\"configured\":false}", pr, 0) && !pr.found);
  char txt[24];
  leftText(78, txt, sizeof txt), assert(!strcmp(txt, "1 h 18 left"));
  leftText(125, txt, sizeof txt), assert(!strcmp(txt, "2 h 05 left"));
  leftText(12, txt, sizeof txt), assert(!strcmp(txt, "12 min left"));
  leftText(0, txt, sizeof txt), assert(!strcmp(txt, "Almost done"));
  leftText(-1, txt, sizeof txt), assert(!*txt);
  puts("desk: all passed");
}
