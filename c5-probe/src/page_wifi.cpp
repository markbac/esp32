/**
 * @file page_wifi.cpp
 * @brief WI-FI tab: your connection (LINK), every network (NETWORKS),
 *        channel crowding (CHANNELS) and speed tests (SPEED).
 *
 * LINK, CHANNELS and SPEED are the shared wifi_diag pages, drawn through a
 * Ui::SubCanvas under the sub-navigation. NETWORKS is drawn here and opens a
 * detail view (security, standards, devices, signal history) on tap.
 */
#include <WiFi.h>
#include <wifi_diag.h>

#include "air_monitor.h"
#include "pages.h"
#include "ui.h"
#include "wifi_scan.h"

using namespace Ui;

namespace {

enum View : uint8_t { LINK, NETWORKS, CHANNELS, SPEED, VIEW_COUNT };
const char *const NAV[] = {"LINK", "NETWORKS", "CHANNELS", "SPEED"};
View view = LINK;

// ---- NETWORKS state
enum Filter : uint8_t { F_ALL, F_24, F_5, F_MINE };
const char *const FILTERS[] = {"ALL", "2.4 GHz", "5 GHz", "MINE"};
Filter filter = F_ALL;
int scroll = 0, detailScroll = 0;
bool detail = false;
uint8_t detailBssid[6];
constexpr int ROW_H = 34;

WifiDiag::Page diagFor(View v) {
  switch (v) {
    case LINK: return WifiDiag::CONNECTION;
    case CHANNELS: return WifiDiag::CHANNELS;
    case SPEED: return WifiDiag::TESTS;
    default: return WifiDiag::PAGE_COUNT;
  }
}

void setView(View v) {
  view = v;
  detail = false;
  scroll = 0;
  WifiDiag::Page p = diagFor(v);
  if (p != WifiDiag::PAGE_COUNT) WifiDiag::enter(p);
  else WifiDiag::leave();
}

// ---------------------------------------------------------------- NETWORKS
bool passes(const WifiScan::Ap &a) {
  switch (filter) {
    case F_24: return a.ch <= 14;
    case F_5: return a.ch > 14;
    case F_MINE: return a.own;
    default: return true;
  }
}
int filtered(int *idx, int max) {
  int n = 0;
  for (int i = 0; i < WifiScan::count() && n < max; i++)
    if (passes(WifiScan::ap(i))) idx[n++] = i;
  return n;
}
const char *authName(uint8_t a) {
  switch (a) {
    case WIFI_AUTH_OPEN: return "Open";
    case WIFI_AUTH_WEP: return "WEP";
    case WIFI_AUTH_WPA_PSK: return "WPA-Personal";
    case WIFI_AUTH_WPA2_PSK: return "WPA2-Personal";
    case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2-Personal";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-Enterprise";
    case WIFI_AUTH_WPA3_PSK: return "WPA3-Personal";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3-Personal";
    case WIFI_AUTH_WAPI_PSK: return "WAPI";
    case WIFI_AUTH_OWE: return "Enhanced Open (OWE)";
    case WIFI_AUTH_WPA3_ENT_192: return "WPA3-Enterprise 192";
    case WIFI_AUTH_WPA3_ENTERPRISE: return "WPA3-Enterprise";
    case WIFI_AUTH_WPA2_WPA3_ENTERPRISE: return "WPA2/WPA3-Enterprise";
    default: return "?";
  }
}
const char *authShort(uint8_t a) {
  switch (a) {
    case WIFI_AUTH_OPEN: return "Open";
    case WIFI_AUTH_WEP: return "WEP";
    case WIFI_AUTH_WPA_PSK: return "WPA";
    case WIFI_AUTH_WPA2_PSK:
    case WIFI_AUTH_WPA_WPA2_PSK: return "WPA2";
    case WIFI_AUTH_WPA3_PSK: return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/3";
    case WIFI_AUTH_OWE: return "OWE";
    default: return "Ent";
  }
}
const char *cipherName(uint8_t c) {
  switch (c) {
    case WIFI_CIPHER_TYPE_NONE: return "none";
    case WIFI_CIPHER_TYPE_WEP40: return "WEP-40";
    case WIFI_CIPHER_TYPE_WEP104: return "WEP-104";
    case WIFI_CIPHER_TYPE_TKIP: return "TKIP";
    case WIFI_CIPHER_TYPE_CCMP: return "CCMP";
    case WIFI_CIPHER_TYPE_TKIP_CCMP: return "TKIP+CCMP";
    case WIFI_CIPHER_TYPE_AES_CMAC128: return "BIP-CMAC";
    case WIFI_CIPHER_TYPE_GCMP: return "GCMP";
    case WIFI_CIPHER_TYPE_GCMP256: return "GCMP-256";
    default: return "?";
  }
}

/** Detail view: everything known about one access point. Replaces the
 *  sub-navigation; BACK returns to the list. */
void drawDetail() {
  int k = -1;
  for (int i = 0; i < WifiScan::count(); i++)
    if (memcmp(WifiScan::ap(i).bssid, detailBssid, 6) == 0) k = i;
  if (k < 0) {
    detail = false;
    return;
  }
  const auto &a = WifiScan::ap(k);
  const AirMonitor::Bss *bs = AirMonitor::bssFor(a.bssid);
  const char *revealed = AirMonitor::revealedSsid(a.bssid);
  char buf[96], t[64], title[48];
  if (a.ssid[0]) strlcpy(title, a.ssid, sizeof title);
  else snprintf(title, sizeof title, revealed[0] ? "(hidden) %s" : "(hidden network)", revealed);
  const char *net = a.joined ? "Yours - connected here" : a.own ? "Yours (mesh unit)" : "Other network";

  // Rows scroll between the signal figure and the BACK button.
  const int top = 68, bottom = CH - 40, vx = 92;
  int y = top + 12 - detailScroll;
  macText(a.bssid, buf);
  y = row(y, "BSSID", buf, WHITE, vx, top, bottom);
  snprintf(buf, sizeof buf, "%d  (%s GHz, %d MHz)", a.ch, a.ch > 14 ? "5" : "2.4", a.width ? a.width : 20);
  y = row(y, "Channel", buf, WHITE, vx, top, bottom);
  buf[0] = 0;
  const char *phy[] = {"b", "g", "n", "a", "ac", "ax"};
  for (int i = 0; i < 6; i++)
    if (a.phy & (1 << i)) snprintf(buf + strlen(buf), sizeof buf - strlen(buf), "%s%s", buf[0] ? "/" : "802.11 ", phy[i]);
  if (a.phy & 0x20) strlcat(buf, "  (Wi-Fi 6)", sizeof buf);
  y = row(y, "Standards", buf[0] ? buf : "?", WHITE, vx, top, bottom);
  uint16_t secCol = a.auth == WIFI_AUTH_OPEN || a.auth == WIFI_AUTH_WEP ? BAD : a.auth == WIFI_AUTH_WPA_PSK ? AMBER : WHITE;
  y = row(y, "Security", authName(a.auth), secCol, vx, top, bottom);
  if (bs && (bs->rsn || bs->wpa1)) {
    y = row(y, "Key management", AirMonitor::akmText(bs->akm, t, sizeof t), WHITE, vx, top, bottom);
    y = row(y, "PMF (802.11w)", bs->pmfRequired ? "required" : bs->pmfCapable ? "capable" : "off",
            bs->pmfRequired ? GOOD : bs->pmfCapable ? WHITE : AMBER, vx, top, bottom);
  } else if (a.auth != WIFI_AUTH_OPEN) {
    y = row(y, "Key management", bs ? "-" : "beacon not heard yet", MID, vx, top, bottom);
  }
  if (bs && (bs->pairwise || bs->group)) {
    char g[24];
    snprintf(buf, sizeof buf, "%s / %s", AirMonitor::cipherText(bs->pairwise, t, sizeof t),
             AirMonitor::cipherText(bs->group, g, sizeof g));
    y = row(y, "Cipher pair/group", buf, (bs->pairwise & 1) ? AMBER : WHITE, vx, top, bottom);
  } else {
    snprintf(buf, sizeof buf, "%s / %s", cipherName(a.pairwise), cipherName(a.group));
    y = row(y, "Cipher pair/group", buf, a.pairwise == WIFI_CIPHER_TYPE_TKIP ? AMBER : WHITE, vx, top, bottom);
  }
  y = row(y, "WPS", a.wps ? "on (PIN / push-button)" : "off", a.wps ? AMBER : WHITE, vx, top, bottom);
  if (!a.ssid[0]) y = row(y, "Hidden name", revealed[0] ? revealed : "not revealed yet", revealed[0] ? GOOD : MID, vx, top, bottom);
  if (a.country[0]) y = row(y, "Country", a.country, WHITE, vx, top, bottom);
  snprintf(buf, sizeof buf, "%d in the last 10 min", AirMonitor::clientsOf(a.bssid));
  y = row(y, "Devices", buf, WHITE, vx, top, bottom);
  if (bs && bs->beaconInterval) {
    snprintf(buf, sizeof buf, "%u TU (%.0f ms)", bs->beaconInterval, bs->beaconInterval * 1.024f);
    y = row(y, "Beacon interval", buf, WHITE, vx, top, bottom);
  }
  y = row(y, "Network", net, a.own ? ACCENT : WHITE, vx, top, bottom);
  ago(a.lastSeen, t, sizeof t);
  y = row(y, "Last seen", t, WHITE, vx, top, bottom);

  int gy = y - 6, gh = 70, gx = 8, gw = CW - 16;  // signal history, last in the scroll
  if (gy + gh > top && gy < bottom) {
    canvas->drawRect(gx, gy, gw, gh, DARK);
    text(u8g2_font_helvR08_tr, GREY, gx + 4, gy + 11, "Signal per scan");
    sparkline(a.hist, a.histN, WifiScan::HIST, gx + 4, gy + 14, gw - 12, gh - 18, true);
  }
  int contentH = (gy + gh + detailScroll) - top + 4;
  detailScroll = constrain(detailScroll, 0, max(0, contentH - (bottom - top)));

  // Fixed parts, painted over anything scrolled under them.
  canvas->fillRect(0, bottom, CW, CH - bottom, BLACK);
  canvas->fillRect(0, 0, CW, top, BLACK);
  header(0, title, a.joined ? "connected here" : a.own ? "yours" : nullptr);
  snprintf(buf, sizeof buf, "%d", a.rssi);
  text(u8g2_font_logisoso28_tn, rssiCol(a.rssi), 8, 60, buf);
  text(u8g2_font_helvR10_tr, GREY, 10 + textW(u8g2_font_logisoso28_tn, buf), 60, "dBm");
  bars(CW - 26, 58, a.rssi);
  scrollBar(top, bottom - top, contentH, detailScroll);
  button(bottomButton(), "BACK");
}

void drawNetworks() {
  if (detail) return drawDetail();
  const int chipsY = bodyY(true), listY = chipsY + NAV_H + 4;
  int idx[WifiScan::MAX_APS];
  int n = filtered(idx, WifiScan::MAX_APS);
  int listH = CH - listY;
  scroll = constrain(scroll, 0, max(0, n * ROW_H - listH));
  if (n == 0) empty(listY, WifiScan::lastScanMs() ? "Nothing here" : "Scanning both bands...");
  int sparkW = landscape() ? 44 : 0;
  int nameW = CW - 30 - 40 - sparkW - (sparkW ? 8 : 0);
  uint32_t now = millis();
  for (int r = 0; r < n; r++) {
    int y = listY + r * ROW_H - scroll;
    if (y + ROW_H <= listY || y >= CH) continue;
    const auto &a = WifiScan::ap(idx[r]);
    bool stale = now - a.lastSeen > 1000 && WifiScan::lastScanMs() - a.lastSeen > 1000;
    if (a.joined) canvas->fillRect(0, y + 2, 3, ROW_H - 4, GOOD);
    else if (a.own) canvas->fillRect(0, y + 2, 3, ROW_H - 4, ACCENT);
    bars(8, y + 22, stale ? -100 : a.rssi);
    char nm[48], name[48], sub[64], rs[8];
    const char *rv = a.ssid[0] ? "" : AirMonitor::revealedSsid(a.bssid);
    if (a.ssid[0]) strlcpy(nm, a.ssid, sizeof nm);
    else snprintf(nm, sizeof nm, rv[0] ? "(hidden) %s" : "(hidden)", rv);
    const uint8_t *nf = a.own ? u8g2_font_helvB10_tr : u8g2_font_helvR10_tr;
    fit(nf, nm, nameW, name, sizeof name);
    text(nf, stale ? MID : a.ssid[0] ? WHITE : GREY, 30, y + 15, name);
    int clients = AirMonitor::clientsOf(a.bssid);
    snprintf(sub, sizeof sub, "ch %d  %s  %s%s", a.ch, a.ch > 14 ? "5G" : "2.4G", authShort(a.auth), a.wifi6 ? "  ax" : "");
    if (clients) snprintf(sub + strlen(sub), sizeof sub - strlen(sub), "  %d dev", clients);
    if (stale) strlcat(sub, "  (gone)", sizeof sub);
    text(u8g2_font_helvR08_tr, a.auth == WIFI_AUTH_OPEN || a.auth == WIFI_AUTH_WEP ? BAD : GREY, 30, y + 28, sub);
    if (sparkW) sparkline(a.hist, a.histN, WifiScan::HIST, CW - 46 - sparkW, y + 6, sparkW, ROW_H - 12, false);
    snprintf(rs, sizeof rs, "%d", a.rssi);
    textR(u8g2_font_helvB10_tr, stale ? MID : rssiCol(a.rssi), CW - 10, y + 21, rs);
    canvas->drawFastHLine(30, y + ROW_H - 1, CW - 36, DARKER);
  }
  char right[40], ag[16];
  if (WifiScan::lastScanMs() == 0) strcpy(right, WifiScan::scanning() ? "scanning..." : "waiting to scan");
  else {
    ago(WifiScan::lastScanMs(), ag, sizeof ag);
    snprintf(right, sizeof right, "%d  %s%s", n, WifiScan::scanning() ? "scanning  " : "", ag);
  }
  chrome(NAV, VIEW_COUNT, view, "Networks", right);
  canvas->fillRect(0, chipsY - 2, CW, NAV_H + 6, BLACK);
  for (int i = 0; i < 4; i++) button(chipRect(i, 4, chipsY), FILTERS[i], filter == i);
  scrollBar(listY, listH, n * ROW_H, scroll);
}

void tapNetworks(int x, int y) {
  if (detail) {
    if (bottomButton().hit(x, y)) detail = false;
    return;
  }
  const int chipsY = bodyY(true), listY = chipsY + NAV_H + 4;
  for (int i = 0; i < 4; i++)
    if (chipRect(i, 4, chipsY).hit(x, y)) {
      filter = (Filter)i;
      scroll = 0;
      return;
    }
  if (y < listY) return;
  int idx[WifiScan::MAX_APS];
  int n = filtered(idx, WifiScan::MAX_APS);
  int r = (y - listY + scroll) / ROW_H;
  if (r >= 0 && r < n) {
    memcpy(detailBssid, WifiScan::ap(idx[r]).bssid, 6);
    detail = true;
    detailScroll = 0;
  }
}

// ---------------------------------------------------------------- page callbacks
void enter() { setView(LINK); }
void leave() {
  WifiDiag::leave();
  detail = false;
}

void draw() {
  if (view == NETWORKS) return drawNetworks();
  subnav(NAV, VIEW_COUNT, view);
  int top = headerY(true);
  SubCanvas area(0, top, CW, CH - top);  // the shared page draws below the sub-navigation
  WifiDiag::draw(diagFor(view), area, u8f, CW, CH - top, -1);
}

void tap(int x, int y) {
  if (!(view == NETWORKS && detail))
    for (int i = 0; i < VIEW_COUNT; i++)
      if (navRect(i, VIEW_COUNT).hit(x, y)) {
        setView((View)i);
        return;
      }
  if (view == NETWORKS) tapNetworks(x, y);
}

void drag(int dy) {
  if (view != NETWORKS) return;
  if (detail) detailScroll -= dy;
  else scroll -= dy;
}

void demand(Radio::Demand &d) {
  d.speedTest = view == SPEED;
  d.channelsPage = view == CHANNELS;
  d.networksPage = view == NETWORKS;
}

}  // namespace

const Page Pages::wifi = {"WI-FI", Ui::Icon::WiFi, enter, leave, draw, tap, drag, demand, nullptr, nullptr};
