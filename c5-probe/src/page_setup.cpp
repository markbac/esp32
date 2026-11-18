/**
 * @file page_setup.cpp
 * @brief SETUP tab: MeshLens pairing, the probe's Wi-Fi network, radio mode,
 *        screen preferences and device information. Changes save immediately.
 *
 * | View   | Contents                                                          |
 * |--------|-------------------------------------------------------------------|
 * | PROBE  | MeshLens pairing code / adoption / placement, name, Forget        |
 * | WI-FI  | current network and status; pick another (keyboard for password) |
 * | RADIO  | mode: Both / Wi-Fi / Zigbee; Bluetooth on / off                   |
 * | SCREEN | brightness, dim after, rotation                                   |
 * | ABOUT  | firmware, identity, battery, climate, memory, uptime              |
 */
#include <WiFi.h>

#include "display.h"
#include "keyboard.h"
#include "net.h"
#include "pages.h"
#include "probe.h"
#include "settings.h"
#include "ui.h"
#include "wifi_scan.h"

using namespace Ui;
using Settings::Mode;
using Settings::Rotation;

namespace {

enum View : uint8_t { PROBE, WIFI, RADIO, SCREEN, ABOUT, VIEW_COUNT };
const char *const NAV[] = {"PROBE", "WI-FI", "RADIO", "SCREEN", "ABOUT"};
View view = PROBE;
int scroll = 0;
uint32_t forgetArmed = 0;
char pendingSsid[33];  // network chosen, waiting for its password
constexpr int NET_ROW = 30;

int body() { return bodyY(true); }

/** A labelled row of option buttons ("segmented control"); returns the next y. */
int options(int y, const char *label, const char *const *names, int n, int on, Rect *rects) {
  text(u8g2_font_helvB08_tr, GREY, 8, y + 10, label);
  const uint8_t *f = fontFor(names, n, chipRect(0, n, 0).w - 6);
  for (int i = 0; i < n; i++) {
    rects[i] = chipRect(i, n, y + 14);
    button(rects[i], names[i], i == on, true, f);
  }
  return y + 14 + NAV_H + 10;
}

// ---------------------------------------------------------------- PROBE
Rect forgetRect() { return bottomButton(); }

void drawProbe() {
  char buf[80];
  int y = body();
  if (Probe::pairingCode()[0]) {
    int bh = 82;
    canvas->fillRoundRect(6, y, CW - 12, bh, 8, PANEL);
    canvas->drawRoundRect(6, y, CW - 12, bh, 8, AMBER);
    textC(u8g2_font_helvB08_tr, AMBER, CW / 2, y + 16, "MESHLENS PAIRING CODE");
    const char *c = Probe::pairingCode();
    snprintf(buf, sizeof buf, "%.3s %.3s", c, c + 3);
    textC(u8g2_font_logisoso32_tn, WHITE, CW / 2, y + 58, buf);
    snprintf(buf, sizeof buf, "Type it in MeshLens  -  %lus left", (unsigned long)(Probe::pairingLeftMs() / 1000));
    textC(u8g2_font_helvR08_tr, GREY, CW / 2, y + bh - 6, buf);
    y += bh + 10;
  } else {
    canvas->fillRoundRect(6, y, CW - 12, 46, 8, PANEL);
    if (Probe::room()[0]) {
      text(u8g2_font_helvB12_tr, WHITE, 14, y + 20, Probe::room());
      text(u8g2_font_helvR08_tr, GREY, 14, y + 37, Probe::spot()[0] ? Probe::spot() : "placement");
    } else {
      text(u8g2_font_helvB10_tr, WHITE, 14, y + 19, Probe::adopted() ? "Not placed yet" : "Not adopted yet");
      text(u8g2_font_helvR08_tr, GREY, 14, y + 36,
           Probe::adopted() ? "Set its room in MeshLens" : "MeshLens finds it on the network");
    }
    textR(u8g2_font_helvB08_tr, Probe::adopted() ? GOOD : AMBER, CW - 14, y + 19, Probe::adopted() ? "ADOPTED" : "NEW");
    y += 58;
  }
  const int vx = 80, bottom = CH - 40;
  y = row(y, "Name", Probe::id(), WHITE, vx, 0, bottom);
  snprintf(buf, sizeof buf, "%s.local", Probe::id());
  y = row(y, "mDNS", buf, WHITE, vx, 0, bottom);
  y = row(y, "Address", Net::connected() ? WiFi.localIP().toString().c_str() : "not connected", WHITE, vx, 0, bottom);
  snprintf(buf, sizeof buf, "http://%s/api", Net::connected() ? WiFi.localIP().toString().c_str() : "-");
  y = row(y, "API", buf, WHITE, vx, 0, bottom);
  snprintf(buf, sizeof buf, "%lu requests", (unsigned long)Probe::apiRequests());
  y = row(y, "API use", buf, WHITE, vx, 0, bottom);
  if (Probe::adopted()) {
    bool armed = forgetArmed && millis() - forgetArmed < 4000;
    button(forgetRect(), armed ? "TAP AGAIN TO FORGET MESHLENS" : "FORGET MESHLENS", armed);
  }
}

void tapProbe(int x, int y) {
  if (!Probe::adopted() || !forgetRect().hit(x, y)) return;
  if (forgetArmed && millis() - forgetArmed < 4000) {
    Probe::forget();
    forgetArmed = 0;
  } else forgetArmed = millis();
}

// ---------------------------------------------------------------- WI-FI
/** Unique network names from the scan, strongest first (the scan is sorted). */
int networks(int *idx, int max) {
  int n = 0;
  for (int i = 0; i < WifiScan::count() && n < max; i++) {
    const auto &a = WifiScan::ap(i);
    if (!a.ssid[0]) continue;
    bool dup = false;
    for (int k = 0; k < n && !dup; k++) dup = strcmp(WifiScan::ap(idx[k]).ssid, a.ssid) == 0;
    if (!dup) idx[n++] = i;
  }
  return n;
}

int netListY() { return body() + 62; }

void passwordDone(bool ok, const char *pw) {
  if (ok) Net::join(pendingSsid, pw);
}
void hiddenSsidDone(bool ok, const char *ssid) {
  if (!ok || !ssid[0]) return;
  strlcpy(pendingSsid, ssid, sizeof pendingSsid);
  char title[64];
  snprintf(title, sizeof title, "Password for %s", ssid);
  Keyboard::open(title, "", 63, true, passwordDone);
}

void drawWifi() {
  char buf[96];
  int idx[WifiScan::MAX_APS];
  int n = networks(idx, WifiScan::MAX_APS);
  const int listY = netListY(), listH = CH - listY;
  int rows = n + 1;  // + "Other network..."
  scroll = constrain(scroll, 0, max(0, rows * NET_ROW - listH));
  const auto &cfg = Settings::get();
  for (int r = 0; r < rows; r++) {
    int y = listY + r * NET_ROW - scroll;
    if (y + NET_ROW <= listY || y >= CH) continue;
    if (r == n) {
      text(u8g2_font_helvB08_tr, ACCENT, 30, y + 19, "Other network (hidden name)...");
      continue;
    }
    const auto &a = WifiScan::ap(idx[r]);
    bool current = strcmp(a.ssid, cfg.ssid) == 0;
    bars(8, y + 21, a.rssi);
    char nm[48];
    fit(current ? u8g2_font_helvB10_tr : u8g2_font_helvR10_tr, a.ssid, CW - 110, nm, sizeof nm);
    text(current ? u8g2_font_helvB10_tr : u8g2_font_helvR10_tr, WHITE, 30, y + 19, nm);
    snprintf(buf, sizeof buf, "%s%s", a.auth == WIFI_AUTH_OPEN ? "open  " : "", a.ch > 14 ? "5G" : "2.4G");
    textR(u8g2_font_helvR08_tr, a.auth == WIFI_AUTH_OPEN ? AMBER : GREY, CW - 10, y + 19, current ? "CURRENT" : buf);
    canvas->drawFastHLine(30, y + NET_ROW - 1, CW - 36, DARKER);
  }
  // Current network card, above the list.
  canvas->fillRect(0, 0, CW, listY - 2, BLACK);
  subnav(NAV, VIEW_COUNT, view);
  header(headerY(true), "Probe's Wi-Fi", Net::connected() ? "connected" : "not connected");
  int y = body();
  canvas->fillRoundRect(6, y, CW - 12, 40, 6, PANEL);
  Net::statusText(buf, sizeof buf);
  char f[64];
  fit(u8g2_font_helvB08_tr, buf, CW - 24, f, sizeof f);
  text(u8g2_font_helvB08_tr, Net::connected() ? GOOD : AMBER, 14, y + 16, f);
  if (Net::connected()) snprintf(buf, sizeof buf, "%s   %d dBm", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  else strcpy(buf, "Tap a network below to change");
  text(u8g2_font_helvR08_tr, GREY, 14, y + 32, buf);
  text(u8g2_font_helvB08_tr, GREY, 8, listY - 6, "CHOOSE A NETWORK");
  scrollBar(listY, listH, rows * NET_ROW, scroll);
}

void tapWifi(int x, int y) {
  const int listY = netListY();
  if (y < listY) return;
  int idx[WifiScan::MAX_APS];
  int n = networks(idx, WifiScan::MAX_APS);
  int r = (y - listY + scroll) / NET_ROW;
  if (r == n) {
    Keyboard::open("Network name (SSID)", "", 32, false, hiddenSsidDone);
    return;
  }
  if (r < 0 || r > n) return;
  const auto &a = WifiScan::ap(idx[r]);
  strlcpy(pendingSsid, a.ssid, sizeof pendingSsid);
  if (a.auth == WIFI_AUTH_OPEN) {
    Net::join(a.ssid, "");
    return;
  }
  char title[64];
  snprintf(title, sizeof title, "Password for %s", a.ssid);
  bool same = strcmp(a.ssid, Settings::get().ssid) == 0;  // re-entering the current one: start from it
  Keyboard::open(title, same ? Settings::get().password : "", 63, true, passwordDone);
}

// ---------------------------------------------------------------- RADIO
Rect modeRects[3], bleRects[2];

void drawRadio() {
  const auto &cfg = Settings::get();
  int y = body();
  const char *modes[] = {"BOTH", "WI-FI", "ZIGBEE"};
  y = options(y, "RADIO MODE", modes, 3, (int)cfg.mode, modeRects);
  const char *explain[3][3] = {
      {"Wi-Fi and Zigbee share the radio.", "Zigbee sniffing slows Wi-Fi while it runs.", ""},
      {"Wi-Fi only: Zigbee is never used and its", "tab is hidden. Best Wi-Fi monitoring.", ""},
      {"Zigbee first: continuous sniffing; Wi-Fi", "monitor and scans off. While sniffing, the", "probe is mostly unreachable over Wi-Fi."}};
  for (int i = 0; i < 3; i++) text(u8g2_font_helvR08_tr, GREY, 8, y + i * 13, explain[(int)cfg.mode][i]);
  y += 46;
  const char *onOff[] = {"ON", "OFF"};
  y = options(y, "BLUETOOTH SCANNING", onOff, 2, cfg.bluetooth ? 0 : 1, bleRects);
  text(u8g2_font_helvR08_tr, GREY, 8, y, cfg.bluetooth ? "Devices and trackers on the BT tab." : "BT tab hidden, no scanning.");
}

void tapRadio(int x, int y) {
  for (int i = 0; i < 3; i++)
    if (modeRects[i].hit(x, y)) Settings::setMode((Mode)i);
  for (int i = 0; i < 2; i++)
    if (bleRects[i].hit(x, y)) Settings::setBluetooth(i == 0);
}

// ---------------------------------------------------------------- SCREEN
Rect dimRects[3], rotRects[3], minusRect, plusRect;
const uint16_t DIM_OPTIONS[3] = {0, 60, 300};

void drawScreen() {
  const auto &cfg = Settings::get();
  int y = body();
  text(u8g2_font_helvB08_tr, GREY, 8, y + 10, "BRIGHTNESS");
  minusRect = {6, y + 14, 50, NAV_H};
  plusRect = {CW - 56, y + 14, 50, NAV_H};
  button(minusRect, "-");
  button(plusRect, "+");
  int bx = 62, bw = CW - 124;
  canvas->fillRoundRect(bx, y + 22, bw, 8, 3, DARKER);
  canvas->fillRoundRect(bx, y + 22, bw * cfg.brightness / 100, 8, 3, ACCENT);
  y += 14 + NAV_H + 10;
  const char *dims[] = {"ALWAYS ON", "DIM 1 MIN", "DIM 5 MIN"};
  int dimOn = cfg.dimAfterS == 0 ? 0 : cfg.dimAfterS <= 60 ? 1 : 2;
  y = options(y, "SCREEN", dims, 3, dimOn, dimRects);
  const char *rots[] = {"AUTO", "PORTRAIT", "LANDSCAPE"};
  int rotOn = cfg.rotation == Rotation::Auto ? 0 : ((int)cfg.rotation & 1) ? 2 : 1;
  y = options(y, "ORIENTATION", rots, 3, rotOn, rotRects);
  text(u8g2_font_helvR08_tr, GREY, 8, y, "Auto follows the motion sensor.");
}

void tapScreen(int x, int y) {
  const auto &cfg = Settings::get();
  if (minusRect.hit(x, y)) Settings::setBrightness(max(10, cfg.brightness - 10));
  if (plusRect.hit(x, y)) Settings::setBrightness(min(100, cfg.brightness + 10));
  for (int i = 0; i < 3; i++)
    if (dimRects[i].hit(x, y)) Settings::setDimAfter(DIM_OPTIONS[i]);
  for (int i = 0; i < 3; i++)
    if (rotRects[i].hit(x, y)) {
      Rotation r = i == 0 ? Rotation::Auto : i == 1 ? Rotation::Portrait : Rotation::Landscape;
      Settings::setRotation(r);
      if (r != Rotation::Auto) Display::setRotation((int)r);
    }
}

// ---------------------------------------------------------------- ABOUT
void drawAbout() {
  char buf[80];
  int y = body() + 12;
  const int vx = 80, bottom = CH;
  y = row(y, "Firmware", Probe::FIRMWARE, WHITE, vx, 0, bottom);
  y = row(y, "Board", "ESP32-C5-Touch-LCD-2.8", WHITE, vx, 0, bottom);
  y = row(y, "Probe", Probe::id(), WHITE, vx, 0, bottom);
  y = row(y, "MAC", WiFi.macAddress().c_str(), WHITE, vx, 0, bottom);
  snprintf(buf, sizeof buf, "%s mode, Bluetooth %s", Settings::modeName(Settings::get().mode),
           Settings::get().bluetooth ? "on" : "off");
  y = row(y, "Radios", buf, WHITE, vx, 0, bottom);
  const auto &e = Probe::env;
  if (!isnan(e.battV)) {
    if (e.battV > 4.3f || e.battV < 2.5f) snprintf(buf, sizeof buf, "USB power (%.2f V)", e.battV);
    else snprintf(buf, sizeof buf, "%d%%  (%.2f V)", constrain((int)((e.battV - 3.3f) / 0.85f * 100), 0, 100), e.battV);
    y = row(y, "Battery", buf, WHITE, vx, 0, bottom);
  }
  if (!isnan(e.tempC)) {
    snprintf(buf, sizeof buf, "%.1f C   %.0f%% RH", e.tempC, e.rh);
    y = row(y, "Climate", buf, WHITE, vx, 0, bottom);
  }
  uint32_t s = millis() / 1000;
  snprintf(buf, sizeof buf, "%luh %02lum", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60));
  y = row(y, "Uptime", buf, WHITE, vx, 0, bottom);
  snprintf(buf, sizeof buf, "%u KB free (min %u)", ESP.getFreeHeap() / 1024, ESP.getMinFreeHeap() / 1024);
  y = row(y, "RAM", buf, WHITE, vx, 0, bottom);
  snprintf(buf, sizeof buf, "%u KB free of %u", ESP.getFreePsram() / 1024, ESP.getPsramSize() / 1024);
  y = row(y, "PSRAM", buf, WHITE, vx, 0, bottom);
  y = row(y, "Motion", e.moving ? "moving" : "still", e.moving ? AMBER : WHITE, vx, 0, bottom);
}

// ---------------------------------------------------------------- page callbacks
void enter() {
  view = PROBE;
  scroll = 0;
}

void draw() {
  if (Keyboard::active()) return Keyboard::draw();
  if (view == WIFI) return drawWifi();  // draws its own chrome (scrolling list)
  subnav(NAV, VIEW_COUNT, view);
  const char *titles[] = {"MeshLens", "Probe's Wi-Fi", "Radios", "Screen", "About"};
  header(headerY(true), titles[view], nullptr);
  switch (view) {
    case PROBE: drawProbe(); break;
    case RADIO: drawRadio(); break;
    case SCREEN: drawScreen(); break;
    case ABOUT: drawAbout(); break;
    default: break;
  }
}

void tap(int x, int y) {
  if (Keyboard::active()) return Keyboard::tap(x, y);
  for (int i = 0; i < VIEW_COUNT; i++)
    if (navRect(i, VIEW_COUNT).hit(x, y)) {
      view = (View)i;
      scroll = 0;
      if (view == WIFI) WifiScan::requestNow();  // fresh list of networks
      return;
    }
  switch (view) {
    case PROBE: tapProbe(x, y); break;
    case WIFI: tapWifi(x, y); break;
    case RADIO: tapRadio(x, y); break;
    case SCREEN: tapScreen(x, y); break;
    default: break;
  }
}

void drag(int dy) {
  if (view == WIFI && !Keyboard::active()) scroll -= dy;
}
void demand(Radio::Demand &d) { d.networksPage = view == WIFI; }
bool fullscreen() { return Keyboard::active(); }

}  // namespace

const Page Pages::setup = {"SETUP", Ui::Icon::Setup, enter, nullptr, draw, tap, drag, demand, nullptr, fullscreen};
void Pages::showPairing() { view = PROBE; }
