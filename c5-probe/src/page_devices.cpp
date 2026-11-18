/**
 * @file page_devices.cpp
 * @brief DEVICES tab: Wi-Fi clients and probe requests seen by the air monitor.
 *
 * CLIENTS lists every station seen talking to an access point (tap one for
 * details); PROBES lists devices searching for networks by name. The action
 * button starts / stops HOP ALL, which leaves your network for up to three
 * minutes to listen on every 2.4 and 5 GHz channel.
 */
#include "air_monitor.h"
#include "net.h"
#include "pages.h"
#include "ui.h"
#include "wifi_scan.h"

using namespace Ui;
using namespace AirMonitor;

namespace {

enum View : uint8_t { CLIENTS, PROBES, VIEW_COUNT };
const char *const NAV[] = {"CLIENTS", "PROBES"};
View view = CLIENTS;
int scroll = 0, detailScroll = 0;
bool detail = false;
uint8_t detailMac[6];
uint32_t hopArmed = 0;
constexpr int ROW = 32;

bool zeroMac(const uint8_t *m) { return !(m[0] | m[1] | m[2] | m[3] | m[4] | m[5]); }

/** Network name for an access point: from the scan, its beacons, or a revealed hidden name. */
const char *apName(const uint8_t *bssid) {
  for (int i = 0; i < WifiScan::count(); i++)
    if (memcmp(WifiScan::ap(i).bssid, bssid, 6) == 0 && WifiScan::ap(i).ssid[0]) return WifiScan::ap(i).ssid;
  const Bss *b = bssFor(bssid);
  if (b) return b->ssid[0] ? b->ssid : b->revealed[0] ? b->revealed : "(hidden)";
  return nullptr;
}
bool apIsOwn(const uint8_t *bssid) {
  for (int i = 0; i < WifiScan::count(); i++)
    if (memcmp(WifiScan::ap(i).bssid, bssid, 6) == 0) return WifiScan::ap(i).own;
  return false;
}
/** Mesh units talk to each other as clients of a backhaul network; their
 *  station address matches a unit's access point address in the middle four
 *  bytes (vendors vary the first and last byte per interface). */
bool isMeshUnit(const uint8_t *mac) {
  for (int i = 0; i < WifiScan::count(); i++)
    if (memcmp(WifiScan::ap(i).bssid + 1, mac + 1, 4) == 0) return true;
  return false;
}

Rect hopButton() { return bottomButton(); }

void drawHopButton() {
  bool armed = hopArmed && millis() - hopArmed < 4000;
  char label[48];
  if (hopping()) snprintf(label, sizeof label, "STOP HOPPING  (%lus left)", (unsigned long)(hopLeftMs() / 1000));
  else if (armed) strcpy(label, "TAP AGAIN: leaves Wi-Fi for 3 min");
  else strcpy(label, "HOP ALL CHANNELS");
  button(hopButton(), label, hopping() || armed);
}

// ---------------------------------------------------------------- detail
void drawDetail() {
  int k = -1;
  for (int i = 0; i < clientCount(); i++)
    if (memcmp(client(i).mac, detailMac, 6) == 0) k = i;
  if (k < 0) {
    detail = false;
    return;
  }
  const AirMonitor::Client &c = client(k);
  char buf[96], t[24];
  const int top = 24, bottom = CH - 40, vx = 84;
  int y = top + 12 - detailScroll;
  macText(c.mac, buf);
  y = row(y, "MAC", buf, WHITE, vx, top, bottom);
  if (isMeshUnit(c.mac)) y = row(y, "Looks like", "a mesh unit (backhaul link)", ACCENT, vx, top, bottom);
  else
    y = row(y, "Address", c.randomMac ? "random (private Wi-Fi address)" : "fixed (manufacturer)",
            c.randomMac ? GREY : WHITE, vx, top, bottom);
  if (!zeroMac(c.bssid)) {
    const char *nm = apName(c.bssid);
    snprintf(buf, sizeof buf, "%s%s", nm ? nm : "unknown network", apIsOwn(c.bssid) ? "  (yours)" : "");
    y = row(y, "Network", buf, apIsOwn(c.bssid) ? ACCENT : WHITE, vx, top, bottom);
    macText(c.bssid, buf);
    y = row(y, "Access point", buf, WHITE, vx, top, bottom);
  }
  snprintf(buf, sizeof buf, "%d  (%s GHz)", c.channel, c.channel > 14 ? "5" : "2.4");
  y = row(y, "Channel", buf, WHITE, vx, top, bottom);
  snprintf(buf, sizeof buf, "%d dBm", c.rssi);
  y = row(y, "Signal", c.rssi ? buf : "not heard sending", c.rssi ? rssiCol(c.rssi) : MID, vx, top, bottom);
  snprintf(buf, sizeof buf, "%lu frames, %lu KB", (unsigned long)c.frames, (unsigned long)(c.bytes / 1024));
  y = row(y, "Traffic", buf, WHITE, vx, top, bottom);
  ago(c.firstSeen, t, sizeof t);
  y = row(y, "First seen", t, WHITE, vx, top, bottom);
  ago(c.lastSeen, t, sizeof t);
  y = row(y, "Last seen", t, WHITE, vx, top, bottom);
  for (int i = 0; i < proberCount(); i++) {
    const Prober &p = prober(i);
    if (memcmp(p.mac, c.mac, 6) != 0) continue;
    for (int s = 0; s < p.nSsids; s++) y = row(y, s == 0 ? "Looks for" : "", p.ssids[s], WHITE, vx, top, bottom);
  }
  int contentH = y + detailScroll - top;
  detailScroll = constrain(detailScroll, 0, max(0, contentH - (bottom - top)));
  canvas->fillRect(0, 0, CW, top, BLACK);
  canvas->fillRect(0, bottom, CW, CH - bottom, BLACK);
  header(0, "Wi-Fi device", c.randomMac ? "private address" : nullptr);
  scrollBar(top, bottom - top, contentH, detailScroll);
  button(bottomButton(), "BACK");
}

// ---------------------------------------------------------------- lists
int drawClients(int listY, int listBottom) {
  int n = clientCount();
  if (n == 0)
    empty(listY, hopping() ? "Listening on every channel..." : "Listening on your Wi-Fi channel...",
          "Devices appear when they send or receive");
  for (int r = 0; r < n; r++) {
    int y = listY + r * ROW - scroll;
    if (y + ROW <= listY || y >= listBottom) continue;
    const AirMonitor::Client &c = client(r);
    bool own = !zeroMac(c.bssid) && apIsOwn(c.bssid);
    if (own) canvas->fillRect(0, y + 3, 3, ROW - 6, ACCENT);
    char mac[20], l2[80], ag[16], f[80];
    macText(c.mac, mac);
    text(u8g2_font_helvB08_tr, c.randomMac ? GREY : WHITE, 8, y + 12, mac);
    int tagX = 8 + textW(u8g2_font_helvB08_tr, mac) + 6;
    if (isMeshUnit(c.mac)) text(u8g2_font_helvR08_tr, ACCENT, tagX, y + 12, "mesh unit");
    else if (c.randomMac) text(u8g2_font_helvR08_tr, MID, tagX, y + 12, "private");
    if (c.rssi) {
      char rs[8];
      snprintf(rs, sizeof rs, "%d", c.rssi);
      textR(u8g2_font_helvB08_tr, rssiCol(c.rssi), CW - 8, y + 12, rs);
    }
    ago(c.lastSeen, ag, sizeof ag);
    const char *nm = zeroMac(c.bssid) ? nullptr : apName(c.bssid);
    snprintf(l2, sizeof l2, "%s%s  ch %d  %lu frames  %s", nm ? "on " : "", nm ? nm : "", c.channel,
             (unsigned long)c.frames, ag);
    fit(u8g2_font_helvR08_tr, l2, CW - 16, f, sizeof f);
    text(u8g2_font_helvR08_tr, own ? ACCENT : GREY, 8, y + 25, f);
    canvas->drawFastHLine(8, y + ROW - 1, CW - 16, DARKER);
  }
  return n * ROW;
}

int drawProbes(int listY, int listBottom) {
  int n = proberCount();
  if (n == 0) empty(listY, "No devices searching yet", "HOP ALL CHANNELS hears more of them");
  for (int r = 0; r < n; r++) {
    int y = listY + r * ROW - scroll;
    if (y + ROW <= listY || y >= listBottom) continue;
    const Prober &p = prober(r);
    char mac[20], l2[200], ag[16], f[96];
    macText(p.mac, mac);
    text(u8g2_font_helvB08_tr, p.randomMac ? GREY : WHITE, 8, y + 12, mac);
    ago(p.lastSeen, ag, sizeof ag);
    snprintf(l2, sizeof l2, "%ux  %d dBm  %s", p.count, p.rssi, ag);
    textR(u8g2_font_helvR08_tr, MID, CW - 8, y + 12, l2);
    l2[0] = 0;
    for (int s = 0; s < p.nSsids; s++) snprintf(l2 + strlen(l2), sizeof l2 - strlen(l2), "%s%s", s ? ", " : "", p.ssids[s]);
    if (!p.nSsids) strlcpy(l2, "any network", sizeof l2);
    else if (p.wildcard) strlcat(l2, " + any", sizeof l2);
    fit(u8g2_font_helvR08_tr, l2, CW - 16, f, sizeof f);
    text(u8g2_font_helvR08_tr, p.nSsids ? WHITE : GREY, 8, y + 25, f);
    canvas->drawFastHLine(8, y + ROW - 1, CW - 16, DARKER);
  }
  return n * ROW;
}

// ---------------------------------------------------------------- page callbacks
void enter() {
  view = CLIENTS;
  detail = false;
  scroll = 0;
}
void leave() { hopArmed = 0; }

void draw() {
  if (detail) return drawDetail();
  const int listY = bodyY(true), listBottom = CH - 40;
  int contentH = view == CLIENTS ? drawClients(listY, listBottom) : drawProbes(listY, listBottom);
  int listH = listBottom - listY;
  scroll = constrain(scroll, 0, max(0, contentH - listH));
  canvas->fillRect(0, listBottom, CW, CH - listBottom, BLACK);
  char right[48];
  if (hopping()) snprintf(right, sizeof right, "hopping ch %d", hopChannel());
  else snprintf(right, sizeof right, "%d seen  ch %d", view == CLIENTS ? clientCount() : proberCount(), Net::channel());
  chrome(NAV, VIEW_COUNT, view, view == CLIENTS ? "Devices on Wi-Fi" : "Searching for networks", right);
  scrollBar(listY, listH, contentH, scroll);
  drawHopButton();
}

void tap(int x, int y) {
  if (detail) {
    if (bottomButton().hit(x, y)) detail = false;
    return;
  }
  for (int i = 0; i < VIEW_COUNT; i++)
    if (navRect(i, VIEW_COUNT).hit(x, y)) {
      view = (View)i;
      scroll = 0;
      return;
    }
  if (hopButton().hit(x, y)) {
    // Hopping leaves your Wi-Fi (and MeshLens) for up to 3 minutes, so it takes a second tap.
    if (hopping()) setHop(false);
    else if (hopArmed && millis() - hopArmed < 4000) {
      setHop(true);
      hopArmed = 0;
    } else hopArmed = millis();
    return;
  }
  const int listY = bodyY(true);
  if (view == CLIENTS && y >= listY && y < CH - 40) {
    int r = (y - listY + scroll) / ROW;
    if (r >= 0 && r < clientCount()) {
      memcpy(detailMac, client(r).mac, 6);
      detail = true;
      detailScroll = 0;
    }
  }
}

void drag(int dy) {
  if (detail) detailScroll -= dy;
  else scroll -= dy;
}

bool available() { return Radio::monitorAllowed(); }

}  // namespace

const Page Pages::devices = {"DEVICES", Ui::Icon::Devices, enter, leave, draw, tap, drag, nullptr, available, nullptr};
