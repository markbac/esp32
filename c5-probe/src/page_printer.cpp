/**
 * @file page_printer.cpp
 * @brief The 3D printer: its panel on HOME, and its own page with temperatures,
 *        filaments and a button for its light.
 *
 * Viewing only: the printer refuses pause and stop from other software while it is
 * signed in to Bambu's cloud. Fills the screen and is opened from HOME, not by a tab.
 */
#include <time.h>

#include "app.h"
#include "pages.h"
#include "printer_ui.h"

using namespace Ui;
using Desk::Job;
using Desk::Printer;
using Desk::Snapshot;

namespace PrinterUi {

uint32_t unixNow() {
  time_t t = time(nullptr);
  return t > 1700000000 ? (uint32_t)t : 0;
}

/** "14:42", with the day if that isn't today ("Mon 14:42"); "" if not known. */
static void clockText(uint32_t at, char *out, size_t n) {
  out[0] = 0;
  if (!at) return;
  time_t t = at;
  struct tm tm;
  localtime_r(&t, &tm);
  struct tm today;
  time_t now = time(nullptr);
  localtime_r(&now, &today);
  const bool other = tm.tm_yday != today.tm_yday || tm.tm_year != today.tm_year;
  strftime(out, n, other ? "%a %H:%M" : "%H:%M", &tm);
}

static const char *jobText(Job j) {
  switch (j) {
    case Job::Preparing: return "Preparing";
    case Job::Printing: return "Printing";
    case Job::Paused: return "Paused";
    case Job::Finished: return "Finished";
    case Job::Stopped: return "Stopped";
    case Job::Idle: return "Ready";
    default: return "Off";
  }
}

static uint16_t jobColour(const Snapshot &s) {
  if (s.printerLost) return MID;
  if (s.printer.attention) return BAD;
  switch (s.printer.job) {
    case Job::Preparing:
    case Job::Printing: return ACCENT;
    case Job::Paused:
    case Job::Stopped: return AMBER;
    case Job::Finished:
    case Job::Idle: return GOOD;
    default: return MID;
  }
}

static void bar(int x, int y, int w, int progress, uint16_t col) {
  canvas->fillRoundRect(x, y, w, 10, 5, DARK);
  int done = progress > 0 ? w * progress / 100 : 0;
  if (done) canvas->fillRoundRect(x, y, max(done, 10), 10, 5, col);
}

/** Details that have stopped coming in are grey, with their age. */
static void ageText(const Snapshot &s, char *out, size_t n) {
  snprintf(out, n, "No news for %u min", (unsigned)max<uint32_t>(1, s.printerAgeS / 60));
}

/** Percentage, time left, finish time, layer and bar: a block 62 px high. */
static void progressBlock(int x, int y, int w, const Snapshot &s, const uint8_t *big) {
  const Printer &p = s.printer;
  const uint16_t main = s.printerLost ? MID : WHITE, sub = s.printerLost ? MID : GREY;
  char pct[8] = "--", a[32], b[40], t[12];
  if (p.progress >= 0) snprintf(pct, sizeof pct, "%d%%", p.progress);
  text(big, main, x, y + 34, pct);
  const int room = w - textW(big, pct) - 10;
  clockText(p.doneAt, t, sizeof t);
  if (s.printerLost) ageText(s, a, sizeof a);
  else if (p.job == Job::Paused) strcpy(a, "Paused");
  else Desk::leftText(p.minsLeft, a, sizeof a);
  char out[48];
  fit(u8g2_font_helvB10_tr, a, room, out, sizeof out);
  textR(u8g2_font_helvB10_tr, main, x + w, y + 16, out);
  b[0] = 0;
  if (p.job != Job::Paused && t[0]) snprintf(b, sizeof b, "Done %s", t);
  if (p.layer > 0 && p.layers > 0) {
    char c[40];
    snprintf(c, sizeof c, "%s%slayer %d/%d", b, b[0] ? ", " : "", p.layer, p.layers);
    // Portrait has no room for both: the finish time matters more.
    if (!b[0] || textW(u8g2_font_helvR08_tr, c) <= room) strcpy(b, c);
  }
  fit(u8g2_font_helvR08_tr, b, room, out, sizeof out);
  textR(u8g2_font_helvR08_tr, sub, x + w, y + 32, out);
  bar(x, y + 42, w, p.progress, s.printerLost ? MID : jobColour(s));
}

/** What is wrong, in a red box. */
static void problemBox(const Desk::Rect &r, const Snapshot &s) {
  const Printer &p = s.printer;
  const uint16_t red = s.printerLost ? MID : BAD;
  canvas->drawRoundRect(r.x, r.y, r.w, r.h, 7, red);
  canvas->drawRoundRect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, 6, red);
  const uint16_t col = s.printerLost ? MID : WHITE;
  // Two lines at the usual size leave room for the line below; anything longer gets the whole box.
  if (textW(u8g2_font_helvB10_tr, p.problem) > (r.w - 20) * 17 / 10) {
    if (textW(u8g2_font_helvR10_tr, p.problem) < (r.w - 20) * 34 / 10)
      wrap(u8g2_font_helvR10_tr, p.problem, r.x + 10, r.y + 18, r.w - 20, 16, col, 4);
    else
      wrap(u8g2_font_helvR08_tr, p.problem, r.x + 10, r.y + 16, r.w - 20, 13, col, 5);
    return;
  }
  wrap(u8g2_font_helvB10_tr, p.problem, r.x + 10, r.y + 20, r.w - 20, 15, col, 2);
  char b[48], out[48];
  if (s.printerLost) ageText(s, b, sizeof b);
  else if (p.progress >= 0) snprintf(b, sizeof b, "%s at %d%%. See Bambu Handy", jobText(p.job), p.progress);
  else snprintf(b, sizeof b, "%s. See Bambu Handy", jobText(p.job));
  fit(u8g2_font_helvR08_tr, b, r.w - 20, out, sizeof out);
  text(u8g2_font_helvR08_tr, GREY, r.x + 10, r.y + r.h - 10, out);
}

static void ended(const Desk::Rect &r, const Snapshot &s) {
  const Printer &p = s.printer;
  char t[12], b[24], out[64];
  clockText(p.doneAt, t, sizeof t);
  snprintf(b, sizeof b, t[0] ? "%s %s" : "%s", jobText(p.job), t);
  canvas->fillCircle(r.x + 16, r.y + 25, 5, jobColour(s));
  text(u8g2_font_helvB14_tr, s.printerLost ? MID : WHITE, r.x + 30, r.y + 32, b);
  fit(u8g2_font_helvR10_tr, p.name, r.w - 20, out, sizeof out);
  text(u8g2_font_helvR10_tr, GREY, r.x + 10, r.y + 56, out);
  if (p.job == Job::Stopped && p.problem[0]) {
    fit(u8g2_font_helvR08_tr, p.problem, r.w - 20, out, sizeof out);
    text(u8g2_font_helvR08_tr, GREY, r.x + 10, r.y + 72, out);
  }
}

void panel(const Desk::Rect &r, const Snapshot &s) {
  const Printer &p = s.printer;
  canvas->fillRoundRect(r.x, r.y, r.w, r.h, 7, PANEL);
  canvas->drawRoundRect(r.x, r.y, r.w, r.h, 7, DARK);
  if (p.attention) return problemBox(r, s);
  if (!p.active()) return ended(r, s);
  char out[64];
  // While it heats, levels and so on, that says more than the job's name.
  const char *top = p.stage[0] ? p.stage : p.name[0] ? p.name : jobText(p.job);
  fit(u8g2_font_helvR08_tr, top, r.w - 20, out, sizeof out);
  text(u8g2_font_helvR08_tr, GREY, r.x + 10, r.y + 15, out);
  progressBlock(r.x + 10, r.y + 20, r.w - 20, s, u8g2_font_helvB18_tr);
}

}  // namespace PrinterUi

namespace {
using namespace PrinterUi;

void enter() { Desk::setOpen(Desk::Open::Printer); }
void leave() { Desk::setOpen(Desk::Open::No); }

void box(int x, int y, int w, int h) { canvas->fillRoundRect(x, y, w, h, 6, PANEL); }

/** "220 / 220" with a degree ring: the fonts used here have no degree sign. */
void tempBox(int x, int y, int w, const char *label, int now, int target, bool lost) {
  const uint8_t *f = u8g2_font_helvB08_tr;
  const uint16_t col = lost ? MID : WHITE;
  box(x, y, w, 36);
  text(u8g2_font_helvR08_tr, GREY, x + 8, y + 14, label);
  char b[20] = "--";
  if (now >= 0 && target > 0) snprintf(b, sizeof b, "%d / %d", now, target);
  else if (now >= 0) snprintf(b, sizeof b, "%d", now);
  text(f, col, x + 8, y + 29, b);
  if (now >= 0) canvas->drawCircle(x + 8 + textW(f, b) + 3, y + 22, 1, col);
}

void trays(int y, int h, const Printer &p, bool lost) {
  box(6, y, CW - 12, h);
  if (!p.nTrays) {
    text(u8g2_font_helvR08_tr, MID, 14, y + h / 2 + 4, "No filament details");
    return;
  }
  const int w = (CW - 12) / p.nTrays;
  for (int i = 0; i < p.nTrays; i++) {
    const Desk::Tray &t = p.trays[i];
    const int x = 6 + i * w, cx = x + 14, cy = y + h / 2;
    if (t.hasColour) canvas->fillCircle(cx, cy, 6, rgb(t.r, t.g, t.b));
    canvas->drawCircle(cx, cy, 6, MID);  // so black filament shows
    if (t.active) {
      canvas->drawCircle(cx, cy, 8, lost ? MID : ACCENT);
      canvas->drawCircle(cx, cy, 9, lost ? MID : ACCENT);
    }
    char out[16];
    fit(u8g2_font_helvR08_tr, t.empty ? "Empty" : t.type, w - 28, out, sizeof out);
    text(u8g2_font_helvR08_tr, t.empty || lost ? MID : t.active ? WHITE : GREY, x + 26, cy + 4, out);
  }
}

void draw() {
  const Snapshot s = Desk::get();
  const Printer &p = s.printer;
  const bool wide = landscape();
  char b[64], out[64];

  canvas->fillCircle(12, 15, 4, jobColour(s));
  if (s.printerLost) ageText(s, b, sizeof b);
  else snprintf(b, sizeof b, "P1S: %s", jobText(p.job));
  text(u8g2_font_helvR10_tr, p.attention && !s.printerLost ? BAD : GREY, 22, 20, b);
  strcpy(b, "--:--");
  if (uint32_t now = unixNow()) clockText(now, b, sizeof b);
  textR(u8g2_font_helvB14_tr, WHITE, CW - 8, 21, b);

  // Portrait has 80 px more height: it goes to the job and to a second row of boxes.
  const int top = 30, topH = 84, mid = wide ? 118 : 126;
  const Desk::Rect head = {6, top, CW - 12, topH};
  if (p.attention) {
    canvas->fillRoundRect(head.x, head.y, head.w, head.h, 7, PANEL);
    problemBox(head, s);
  } else if (p.active()) {
    const char *line = p.stage[0] ? p.stage : p.name;
    fit(u8g2_font_helvR10_tr, line, CW - 16, out, sizeof out);
    text(u8g2_font_helvR10_tr, GREY, 8, top + 14, out);
    progressBlock(8, top + 24, CW - 16, s, u8g2_font_helvB24_tr);
  } else if (p.job == Job::Finished || p.job == Job::Stopped) {
    ended(head, s);
  } else {
    textC(u8g2_font_helvB14_tr, s.printerLost ? MID : WHITE, CW / 2, top + 38, p.job == Job::Idle ? "Ready to print" : "The printer is off");
    if (p.job == Job::Offline) textC(u8g2_font_helvR08_tr, GREY, CW / 2, top + 58, "or not on the network");
  }

  const char *speed = p.speed[0] ? p.speed : "--";
  if (wide) {
    const int w = (CW - 24) / 3;
    tempBox(6, mid, w, "Nozzle", p.nozzle, p.nozzleTarget, s.printerLost);
    tempBox(12 + w, mid, w, "Bed", p.bed, p.bedTarget, s.printerLost);
    box(18 + 2 * w, mid, w, 36);
    text(u8g2_font_helvR08_tr, GREY, 26 + 2 * w, mid + 14, "Speed");
    text(u8g2_font_helvB08_tr, s.printerLost ? MID : WHITE, 26 + 2 * w, mid + 29, speed);
    trays(160, 32, p, s.printerLost);
  } else {
    const int w = (CW - 18) / 2;
    tempBox(6, mid, w, "Nozzle", p.nozzle, p.nozzleTarget, s.printerLost);
    tempBox(12 + w, mid, w, "Bed", p.bed, p.bedTarget, s.printerLost);
    box(6, mid + 42, CW - 12, 28);
    text(u8g2_font_helvR08_tr, GREY, 14, mid + 60, "Speed");
    textR(u8g2_font_helvB08_tr, s.printerLost ? MID : WHITE, CW - 14, mid + 60, speed);
    trays(mid + 76, 40, p, s.printerLost);
  }

  const Desk::Rect l = Desk::printerLightButton(CW, CH), h = Desk::printerHomeButton(CW, CH);
  const bool ok = p.light.known && !s.printerLost, on = ok && p.light.on;
  canvas->fillRoundRect(l.x, l.y, l.w, l.h, 6, on ? LIT : ok ? PANEL : BLACK);
  canvas->drawRoundRect(l.x, l.y, l.w, l.h, 6, on ? LIT : DARK);
  textC(u8g2_font_helvB10_tr, on ? LIT_TEXT : ok ? WHITE : MID, l.x + l.w / 2, l.y + 23, on ? "Light on" : ok ? "Light off" : "Light");
  canvas->fillRoundRect(h.x, h.y, h.w, h.h, 6, SELECTED);
  textC(u8g2_font_helvB10_tr, WHITE, h.x + h.w / 2, h.y + 23, "Home");
}

void tap(int x, int y) {
  if (Desk::printerLightButton(CW, CH).has(x, y)) Desk::tapPrinterLight();
  else if (Desk::printerHomeButton(CW, CH).has(x, y)) App::open(Pages::home);
}

bool fullscreen() { return true; }

}  // namespace

const Page Pages::printer = {"PRINTER", Ui::Icon::Home, enter, leave, draw, tap, nullptr, nullptr, nullptr, fullscreen};
