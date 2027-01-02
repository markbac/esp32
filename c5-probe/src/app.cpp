/**
 * @file app.cpp
 * @brief Tabs, alert banner, page dispatch and the frame loop.
 */
#include "app.h"

#include "air_monitor.h"
#include "desk.h"
#include "display.h"
#include "input.h"
#include "keyboard.h"
#include "pages.h"
#include "probe.h"
#include "radio.h"
#include "ui.h"
#include "zigbee_scan.h"

using namespace Ui;

namespace App {

static const Page *const ALL[] = {&Pages::home, &Pages::wifi, &Pages::devices, &Pages::zigbee,
                                  &Pages::bluetooth, &Pages::alerts, &Pages::setup};
static constexpr int N_ALL = sizeof ALL / sizeof ALL[0];
static const Page *page = &Pages::home;
static uint32_t seenAlerts = 0;               // alert serial the user has looked at
static uint32_t bannerUntil = 0, bannerSerial = 0;
static uint32_t lastInput = 0;                // last touch, for going back to HOME
static constexpr uint32_t HOME_AFTER_MS = 60000, HOME_AFTER_TEST_MS = 300000;

static bool isAvailable(const Page &p) { return !p.available || p.available(); }
static bool isFullscreen() { return page->fullscreen && page->fullscreen(); }

/** Tabs currently shown, in order. */
static int visibleTabs(const Page **out) {
  int n = 0;
  for (int i = 0; i < N_ALL; i++)
    if (isAvailable(*ALL[i])) out[n++] = ALL[i];
  return n;
}

static Rect tabRect(int i, int n) {
  if (landscape()) {
    int th = SH / n;
    return {SW - TAB_W, i * th, TAB_W, th};
  }
  int tw = SW / n;
  return {i * tw, SH - TAB_H, i == n - 1 ? SW - i * tw : tw, TAB_H};
}

/** HOME, the lamp pages and the printer fill the screen but still show banners; the keyboard doesn't. */
static bool onDesk() { return page == &Pages::home || page == &Pages::lamp || page == &Pages::effects || page == &Pages::printer; }
static bool bannerAllowed() { return !isFullscreen() || onDesk(); }

const Page &current() { return *page; }
bool unseenAlerts() { return AirMonitor::alertSerial() != seenAlerts; }

void open(const Page &p) {
  if (&p == page || !isAvailable(p)) return;
  if (page->leave) page->leave();
  page = &p;
  if (page->enter) page->enter();
  if (page == &Pages::alerts) seenAlerts = AirMonitor::alertSerial();
}

// ---------------------------------------------------------------- drawing
static void drawTabs() {
  const Page *tabs[N_ALL];
  int n = visibleTabs(tabs);
  if (landscape()) {
    canvas->fillRect(SW - TAB_W, 0, TAB_W, SH, DARKER);
    canvas->drawFastVLine(SW - TAB_W, 0, SH, DARK);
  } else {
    canvas->fillRect(0, SH - TAB_H, SW, TAB_H, DARKER);
    canvas->drawFastHLine(0, SH - TAB_H, SW, DARK);
  }
  for (int i = 0; i < n; i++) {
    Rect r = tabRect(i, n);
    bool on = tabs[i] == page;
    if (on) canvas->fillRoundRect(r.x + 2, r.y + 2, r.w - 4, r.h - 4, 6, SELECTED);
    uint16_t col = on ? WHITE : GREY;
    icon(tabs[i]->icon, r.x + r.w / 2, r.y + r.h / 2 - 6, on ? ACCENT : GREY);
    // Seven tabs are tight in portrait: a smaller label where the usual one won't fit.
    const uint8_t *f = textW(u8g2_font_5x7_tr, tabs[i]->label) <= r.w - 2 ? u8g2_font_5x7_tr : u8g2_font_4x6_tr;
    textC(f, col, r.x + r.w / 2, r.y + r.h / 2 + 14, tabs[i]->label);
    // Status dots: unseen alert, pairing waiting, Zigbee busy, hopping.
    uint16_t dot = 0;
    if (tabs[i] == &Pages::alerts && unseenAlerts()) dot = BAD;
    if (tabs[i] == &Pages::setup && Probe::pairingCode()[0]) dot = AMBER;
    if (tabs[i] == &Pages::zigbee && (ZigbeeScan::running() || ZigbeeScan::sniffing())) dot = ZB;
    if (tabs[i] == &Pages::devices && AirMonitor::hopping()) dot = ACCENT;
    if (dot) canvas->fillCircle(r.x + r.w - 8, r.y + 7, 3, dot);
  }
}

static Rect bannerRect() { return {4, CH - 50, CW - 8, 44}; }

static void drawBanner() {
  if (!AirMonitor::alertCount()) return;
  uint32_t s = AirMonitor::alertSerial();
  if (s != bannerSerial) {  // new alert: show it unless the alerts page is open
    bannerSerial = s;
    bool danger = AirMonitor::alert(0).sev == AirMonitor::DANGER;
    // Only serious ones pop up over HOME (it has its own line for alerts) and the printer.
    if (page != &Pages::alerts && (!onDesk() || danger)) bannerUntil = millis() + 10000;
    if (danger) Display::wake();
  }
  if (millis() > bannerUntil || !bannerAllowed()) return;
  const auto &a = AirMonitor::alert(0);
  Rect r = bannerRect();
  uint16_t col = a.sev == AirMonitor::DANGER ? BAD : a.sev == AirMonitor::WARN ? AMBER : ACCENT;
  canvas->fillRoundRect(r.x, r.y, r.w, r.h, 6, rgb(36, 12, 12));
  canvas->drawRoundRect(r.x, r.y, r.w, r.h, 6, col);
  const char *kind = a.sev == AirMonitor::DANGER ? "ALERT" : a.sev == AirMonitor::WARN ? "WARNING" : "NOTICE";
  char h[40];
  snprintf(h, sizeof h, "%s  -  tap to see", kind);
  text(u8g2_font_helvB08_tr, col, r.x + 8, r.y + 14, h);
  char f[96];
  fit(u8g2_font_helvR08_tr, a.text, r.w - 16, f, sizeof f);
  text(u8g2_font_helvR08_tr, WHITE, r.x + 8, r.y + 32, f);
}

static char code[12] = "";
static uint32_t codeHiddenAt = 0;  // tapped away, for a while
static constexpr uint32_t CODE_AWAY_MS = 30000;

void joinCode(const char *c) { strlcpy(code, c ? c : "", sizeof code); }
static bool codeShown() { return code[0] && page == &Pages::home && millis() > bannerUntil && (!codeHiddenAt || millis() - codeHiddenAt > CODE_AWAY_MS); }

static void drawCode() {
  if (!codeShown()) return;
  Rect r = bannerRect();
  canvas->fillRoundRect(r.x, r.y, r.w, r.h, 6, DARKER);
  canvas->drawRoundRect(r.x, r.y, r.w, r.h, 6, ACCENT);
  textC(u8g2_font_helvR08_tr, GREY, r.x + r.w / 2, r.y + 14, "Type this on ESP Fleet's Devices page");
  textC(u8g2_font_helvB14_tr, WHITE, r.x + r.w / 2, r.y + 35, code);
}

void message(const char *title, const char *words) {
  Display::wake();
  canvas->fillScreen(BLACK);
  u8f.begin(*canvas);
  u8f.setFontMode(1);
  textC(u8g2_font_helvB12_tr, WHITE, SW / 2, SH / 2 - 14, title);
  textC(u8g2_font_helvR08_tr, GREY, SW / 2, SH / 2 + 10, words);
  Display::push();
}

static void drawFrame() {
  layout(isFullscreen());
  canvas->fillScreen(BLACK);
  u8f.begin(*canvas);
  u8f.setFontMode(1);
  if (page->draw) page->draw();
  u8f.begin(*canvas);  // a shared page may have bound the text renderer elsewhere
  drawBanner();
  drawCode();
  if (!isFullscreen()) drawTabs();
  Display::push();
}

// ---------------------------------------------------------------- input
static bool onBanner(int x, int y) { return ((bannerAllowed() && millis() < bannerUntil) || codeShown()) && bannerRect().hit(x, y); }

void tap(int x, int y) {
  lastInput = millis();
  layout(isFullscreen());
  if (codeShown() && bannerRect().hit(x, y)) {
    codeHiddenAt = millis() | 1;
    return;
  }
  if (onBanner(x, y)) {
    bannerUntil = 0;
    open(Pages::alerts);
    return;
  }
  if (!isFullscreen()) {
    const Page *tabs[N_ALL];
    int n = visibleTabs(tabs);
    for (int i = 0; i < n; i++)
      if (tabRect(i, n).hit(x, y)) {
        if (tabs[i] == page) {  // tapping the open tab: back to its first view
          if (page->enter) page->enter();
        } else {
          open(*tabs[i]);
        }
        return;
      }
  }
  if (x < CW && y < CH && page->tap) page->tap(x, y);
}

bool hold(int x, int y) {
  lastInput = millis();
  layout(isFullscreen());
  return page->hold && x < CW && y < CH && !onBanner(x, y) && page->hold(x, y);
}
/** The page that took the finger keeps it, even if another one opens meanwhile. */
static const Page *slider = nullptr;
bool press(int x, int y) {
  lastInput = millis();
  layout(isFullscreen());
  const bool taken = page->press && x < CW && y < CH && !onBanner(x, y) && page->press(x, y);
  slider = taken ? page : nullptr;
  return taken;
}
void slide(int x, int y) {
  lastInput = millis();
  if (slider == page && page->slide) page->slide(x, y);
}
void release() {
  lastInput = millis();
  if (slider == page && page->release) page->release();
  slider = nullptr;
}

void drag(int dy) {
  lastInput = millis();
  if (page->drag) page->drag(dy);
}

// ---------------------------------------------------------------- loop
void begin() {
  Input::begin({tap, drag, hold, press, slide, release});
  if (page->enter) page->enter();
}

void poll() {
  // A tab can disappear when the mode changes: fall back to WI-FI.
  if (!isAvailable(*page)) open(Pages::wifi);

  Radio::Demand d;
  if (page->demand) page->demand(d);
  Radio::update(d);

  // A pairing request from MeshLens opens SETUP > PROBE and wakes the screen.
  static bool wasPairing = false;
  bool pairing = Probe::pairingCode()[0];
  if (pairing && !wasPairing) {
    open(Pages::setup);
    Pages::showPairing();
    Display::wake();
  }
  wasPairing = pairing;

  // The printer stopped for a fault: light up a dimmed screen, once.
  static bool wasAttention = false;
  bool attention = Desk::needsAttention();
  if (attention && !wasAttention) Display::wake();
  wasAttention = attention;

  // Left alone: back to HOME, unless something is running or being typed.
  if (Input::touching() || pairing || Keyboard::active() || AirMonitor::hopping() || ZigbeeScan::running() ||
      ZigbeeScan::sniffing() || (page == &Pages::printer && Desk::printing()))
    lastInput = millis();
  if (page != &Pages::home && millis() - lastInput > (d.speedTest ? HOME_AFTER_TEST_MS : HOME_AFTER_MS)) open(Pages::home);
  if (page == &Pages::alerts) seenAlerts = AirMonitor::alertSerial();

  static uint32_t lastDraw = 0;
  static int drawnRotation = -1;
  uint32_t now = millis();
  uint32_t every = Input::touching() ? 40 : 250;
  if (now - lastDraw >= every || drawnRotation != rotation) {
    lastDraw = now;
    drawnRotation = rotation;
    drawFrame();
  }
}

}  // namespace App
