/**
 * @file page_home.cpp
 * @brief HOME: what the probe shows on the desk. Network, office temperature and
 *        clock along the top, office lights in the middle, latest alert and TOOLS below.
 *
 * Fills the screen (no tab bar); TOOLS opens the other tabs. The app comes back
 * here by itself after a minute without a touch.
 */
#include <time.h>

#include "air_monitor.h"
#include "app.h"
#include "desk.h"
#include "pages.h"
#include "ui.h"

using namespace Ui;

namespace {

constexpr uint16_t LIT = rgb(255, 176, 0), LIT_TEXT = rgb(32, 20, 0), OFF_TEXT = rgb(200, 200, 200);

void enter() { Desk::setOpen(true); }
void leave() { Desk::setOpen(false); }

void lightButton(const Desk::Rect &r, const char *name, const Desk::LightState &s, bool lost) {
  const bool ok = s.known && !lost, on = ok && s.on;
  canvas->fillRoundRect(r.x, r.y, r.w, r.h, 7, on ? LIT : ok ? PANEL : BLACK);
  canvas->drawRoundRect(r.x, r.y, r.w, r.h, 7, on ? LIT : DARK);
  const int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
  textC(u8g2_font_helvB12_tr, on ? LIT_TEXT : ok ? WHITE : MID, cx, cy, name);
  textC(u8g2_font_helvR08_tr, on ? LIT_TEXT : ok ? GREY : MID, cx, cy + 15, ok ? (on ? "On" : "Off") : "No answer");
}

/** "17.8" + degree ring + "C  58%", right-aligned at xr. The fonts used here have no degree sign. */
void roomText(const Desk::Room &room, int xr, int y) {
  if (!room.hasTemp) return;
  const uint8_t *f = u8g2_font_helvB10_tr;
  const uint16_t col = room.old(millis()) ? MID : WHITE;
  char t[12], c[16] = "C";
  snprintf(t, sizeof t, "%.1f", room.tempC);
  if (room.hasRh) snprintf(c, sizeof c, "C  %d%%", (int)lroundf(room.rh));
  int x = xr - textW(f, c);
  text(f, col, x, y, c);
  canvas->drawCircle(x - 4, y - 9, 2, col);
  textR(f, col, x - 8, y, t);
}

void draw() {
  using namespace Desk;
  const Layout l = layout(CW, CH);
  const Snapshot s = get();

  char net[40];
  uint16_t dot = BAD;
  switch (s.net) {
    case Link::NoWifi: strcpy(net, AirMonitor::hopping() ? "Scanning channels" : "No Wi-Fi"); break;
    case Link::Checking: strcpy(net, "Checking..."), dot = MID; break;
    case Link::NoRouter: strcpy(net, "Router not answering"); break;
    case Link::NoInternet: strcpy(net, "No internet"); break;
    case Link::Online: snprintf(net, sizeof net, "Online  %d ms", s.routerMs), dot = GOOD; break;
  }
  if (s.net == Link::Online && s.routerMs < 0) strcpy(net, "Online");
  canvas->fillCircle(12, 15, 4, dot);
  text(u8g2_font_helvR10_tr, dot == BAD ? BAD : GREY, 22, 20, net);

  char clock[8] = "--:--";
  time_t now = time(nullptr);
  if (now > 1700000000) {
    struct tm t;
    localtime_r(&now, &t);
    strftime(clock, sizeof clock, "%H:%M", &t);
  }
  textR(u8g2_font_helvB14_tr, WHITE, CW - 8, 21, clock);
  // Beside the clock when there is room, otherwise on its own line.
  if (landscape()) roomText(s.room, CW - 8 - textW(u8g2_font_helvB14_tr, "00:00") - 14, 20);
  else roomText(s.room, CW - 8, 42);
  if (!landscape()) text(u8g2_font_helvR10_tr, GREY, 8, 42, "Office");

  for (int i = 0; i < NUM_LIGHTS; i++) lightButton(l.light[i], LIGHTS[i].name, s.lights[i], s.lost);
  bool anyOn = false;
  for (const auto &x : s.lights) anyOn |= !s.lost && x.known && x.on;
  const Desk::Rect &o = l.allOff;
  canvas->fillRoundRect(o.x, o.y, o.w, o.h, 7, anyOn ? PANEL : BLACK);
  canvas->drawRoundRect(o.x, o.y, o.w, o.h, 7, DARK);
  textC(u8g2_font_helvB12_tr, anyOn ? OFF_TEXT : MID, o.x + o.w / 2, o.y + o.h / 2 + 6, "All off");

  const Desk::Rect &a = l.alert;
  canvas->fillRoundRect(a.x, a.y, a.w, a.h, 6, PANEL);
  if (App::unseenAlerts() && AirMonitor::alertCount()) {
    const auto &al = AirMonitor::alert(0);
    uint16_t col = al.sev == AirMonitor::DANGER ? BAD : al.sev == AirMonitor::WARN ? AMBER : ACCENT;
    canvas->fillRect(a.x, a.y + 5, 3, a.h - 10, col);
    wrap(u8g2_font_helvR08_tr, al.text, a.x + 9, a.y + 15, a.w - 14, 12, WHITE, 2);
  } else {
    text(u8g2_font_helvR08_tr, GREY, a.x + 9, a.y + a.h / 2 + 4, "No new alerts");
  }
  const Desk::Rect &t = l.tools;
  canvas->fillRoundRect(t.x, t.y, t.w, t.h, 6, SELECTED);
  textC(u8g2_font_helvB10_tr, WHITE, t.x + t.w / 2, t.y + t.h / 2 + 5, "Tools");
}

void tap(int x, int y) {
  int h = Desk::hit(Desk::layout(CW, CH), x, y);
  if (h >= 0) Desk::tapLight(h);
  else if (h == Desk::HIT_ALL_OFF) Desk::allOff();
  else if (h == Desk::HIT_ALERT) App::open(Pages::alerts);
  else if (h == Desk::HIT_TOOLS) App::open(Pages::wifi);
}

bool fullscreen() { return true; }

}  // namespace

const Page Pages::home = {"HOME", Ui::Icon::Home, enter, leave, draw, tap, nullptr, nullptr, nullptr, fullscreen};
