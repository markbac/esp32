/**
 * @file page_ble.cpp
 * @brief BT tab: Bluetooth LE devices and trackers; tap one to find it.
 *
 * Views: ALL, TRACKERS (Apple Find My, SmartTag, Tile, Google Find My,
 * Chipolo), NAMED. The find view shows live signal, proximity, warmer /
 * colder and the last minute, and scans harder while it is open.
 */
#include "ble_scan.h"
#include "pages.h"
#include "settings.h"
#include "ui.h"

using namespace Ui;
using namespace BleScan;

namespace {

enum View : uint8_t { ALL, TRACKERS, NAMED, VIEW_COUNT };
const char *const NAV[] = {"ALL", "TRACKERS", "NAMED"};
View view = ALL;
int scroll = 0;
bool finding = false;
uint8_t findAddr[6];
constexpr int ROW = 32;

bool passes(const Dev &d) {
  if (millis() - d.lastSeen > 300000) return false;  // gone for 5 minutes
  switch (view) {
    case TRACKERS: return isTracker(d.kind);
    case NAMED: return d.name[0];
    default: return true;
  }
}
int filtered(int *idx, int max) {
  int n = 0;
  for (int i = 0; i < count() && n < max; i++)
    if (passes(dev(i))) idx[n++] = i;
  return n;
}
uint16_t kindCol(const Dev &d) {
  if (isTracker(d.kind)) return BAD;
  if (d.kind == K_APPLE || d.kind == K_AIRPODS) return GREY;
  return d.kind ? ACCENT : MID;
}
void label(const Dev &d, char *out, size_t n) {
  if (d.name[0]) strlcpy(out, d.name, n);
  else if (d.kind) strlcpy(out, kindName(d.kind), n);
  else if (const char *c = companyName(d.company)) snprintf(out, n, "%s device", c);
  else strlcpy(out, "Unknown device", n);
}
void addrText(const Dev &d, char *out) {
  sprintf(out, "%02X:%02X:%02X:%02X:%02X:%02X", d.addr[0], d.addr[1], d.addr[2], d.addr[3], d.addr[4], d.addr[5]);
}
const char *proximity(int rssi) {
  if (rssi >= -50) return "VERY CLOSE";
  if (rssi >= -62) return "NEAR";
  if (rssi >= -75) return "IN THE ROOM";
  if (rssi >= -88) return "FAR";
  return "AT THE EDGE";
}

void stopFinding() {
  if (finding) follow(nullptr);
  finding = false;
}

// ---------------------------------------------------------------- find view
void drawFind() {
  const Dev *d = find(findAddr);
  char buf[80], t[24], title[40];
  if (!d) return stopFinding();
  label(*d, title, sizeof title);

  int hn;
  const int8_t *h = followHistory(hn);
  int now = -128, prev = -128;
  for (int i = max(0, hn - 3); i < hn; i++) now = max(now, (int)h[i]);         // best of the last 3 s
  for (int i = max(0, hn - 8); i < hn - 3; i++) prev = max(prev, (int)h[i]);   // the 5 s before
  bool heard = now > -128;
  int shown = heard ? now : d->rssiAvg;
  const char *trend = !heard || prev == -128 ? "" : now > prev + 3 ? "WARMER" : now < prev - 3 ? "COLDER" : "STEADY";

  header(0, title, isTracker(d->kind) ? "tracker" : nullptr);
  snprintf(buf, sizeof buf, "%d", shown);
  text(u8g2_font_logisoso32_tn, heard ? rssiCol(shown) : MID, 8, 64, buf);
  text(u8g2_font_helvR10_tr, GREY, 12 + textW(u8g2_font_logisoso32_tn, buf), 64, "dBm");
  textR(u8g2_font_helvB10_tr, heard ? WHITE : MID, CW - 8, 42, heard ? proximity(shown) : "NOT HEARD");
  textR(u8g2_font_helvB08_tr, !strcmp(trend, "WARMER") ? GOOD : !strcmp(trend, "COLDER") ? BAD : GREY, CW - 8, 60, trend);

  int mx = 8, mw = CW - 16, my = 72;  // meter, -100..-40 dBm
  canvas->fillRoundRect(mx, my, mw, 12, 4, DARKER);
  if (heard) canvas->fillRoundRect(mx, my, max(6, (constrain(shown, -100, -40) + 100) * mw / 60), 12, 4, rssiCol(shown));
  int gy = my + 18, gh = landscape() ? 50 : 66;  // last minute
  canvas->drawRect(mx, gy, mw, gh, DARK);
  text(u8g2_font_helvR08_tr, GREY, mx + 4, gy + 11, "last 60 s");
  sparkline(h, hn, HIST, mx + 4, gy + 14, mw - 8, gh - 18, true, false);

  int y = gy + gh + 14;
  const int bottom = CH - 40, vx = 70;
  addrText(*d, buf);
  y = row(y, "Address", buf, WHITE, vx, 0, bottom);
  snprintf(buf, sizeof buf, "%s%s", d->addrType ? (d->randomStatic ? "random static" : "random (private)") : "public",
           d->connectable ? ", connectable" : "");
  y = row(y, "Type", buf, WHITE, vx, 0, bottom);
  if (d->kind) y = row(y, "Kind", kindName(d->kind), isTracker(d->kind) ? BAD : WHITE, vx, 0, bottom);
  if (d->company != 0xFFFF) {
    const char *cn = companyName(d->company);
    snprintf(buf, sizeof buf, "%s (0x%04X)", cn ? cn : "company", d->company);
    y = row(y, "Maker", buf, WHITE, vx, 0, bottom);
  }
  if (d->nUuids) {
    buf[0] = 0;
    for (int i = 0; i < d->nUuids; i++) snprintf(buf + strlen(buf), sizeof buf - strlen(buf), "%s%04X", i ? " " : "", d->uuids[i]);
    y = row(y, "Services", buf, WHITE, vx, 0, bottom);
  }
  if (d->txPower != -128) {
    snprintf(buf, sizeof buf, "%d dBm", d->txPower);
    y = row(y, "TX power", buf, WHITE, vx, 0, bottom);
  }
  ago(d->firstSeen, t, sizeof t);
  snprintf(buf, sizeof buf, "first %s, %lu adverts", t, (unsigned long)d->count);
  y = row(y, "Seen", buf, WHITE, vx, 0, bottom);
  button(bottomButton(), "BACK");
}

// ---------------------------------------------------------------- list
void drawList() {
  int idx[MAX_DEVS];
  int n = filtered(idx, MAX_DEVS);
  const int listY = bodyY(true), listH = CH - listY;
  scroll = constrain(scroll, 0, max(0, n * ROW - listH));
  uint32_t now = millis();
  if (n == 0) empty(listY, view == TRACKERS ? "No trackers nearby" : "Listening...");
  for (int r = 0; r < n; r++) {
    int y = listY + r * ROW - scroll;
    if (y + ROW <= listY || y >= CH) continue;
    const Dev &d = dev(idx[r]);
    bool fresh = now - d.lastSeen < 30000;
    canvas->fillCircle(10, y + 9, 4, fresh ? kindCol(d) : DARK);
    char nm[48], f[80], l2[96], a[20], rs[8];
    label(d, nm, sizeof nm);
    fit(u8g2_font_helvB08_tr, nm, CW - 70, f, sizeof f);
    text(u8g2_font_helvB08_tr, fresh ? WHITE : MID, 20, y + 13, f);
    snprintf(rs, sizeof rs, "%d", d.rssiAvg);
    textR(u8g2_font_helvB10_tr, fresh ? rssiCol(d.rssiAvg) : MID, CW - 8, y + 14, rs);
    addrText(d, a);
    const char *cn = companyName(d.company);
    snprintf(l2, sizeof l2, "%s%s  %s%s", a, d.addrType ? "" : " public", d.name[0] && d.kind ? kindName(d.kind) : cn ? cn : "",
             fresh ? "" : "  gone");
    if (isTracker(d.kind) && d.lastSeen - d.firstSeen > 60000)
      snprintf(l2 + strlen(l2), sizeof l2 - strlen(l2), "  near %lu min", (unsigned long)((d.lastSeen - d.firstSeen) / 60000));
    fit(u8g2_font_helvR08_tr, l2, CW - 28, f, sizeof f);
    text(u8g2_font_helvR08_tr, isTracker(d.kind) ? AMBER : GREY, 20, y + 26, f);
    canvas->drawFastHLine(20, y + ROW - 1, CW - 28, DARKER);
  }
  int trackers = 0, nearby = 0;
  for (int i = 0; i < count(); i++)
    if (now - dev(i).lastSeen < 300000) {
      nearby++;
      trackers += isTracker(dev(i).kind);
    }
  char right[40];
  if (trackers) snprintf(right, sizeof right, "%d nearby  %d tracker%s", nearby, trackers, trackers == 1 ? "" : "s");
  else snprintf(right, sizeof right, "%d nearby", nearby);
  chrome(NAV, VIEW_COUNT, view, "Bluetooth", right);
  scrollBar(listY, listH, n * ROW, scroll);
}

// ---------------------------------------------------------------- page callbacks
void enter() {
  stopFinding();
  view = ALL;
  scroll = 0;
}
void leave() { stopFinding(); }
void draw() { finding ? drawFind() : drawList(); }

void tap(int x, int y) {
  if (finding) {
    if (bottomButton().hit(x, y)) stopFinding();
    return;
  }
  for (int i = 0; i < VIEW_COUNT; i++)
    if (navRect(i, VIEW_COUNT).hit(x, y)) {
      view = (View)i;
      scroll = 0;
      return;
    }
  const int listY = bodyY(true);
  if (y < listY) return;
  int idx[MAX_DEVS];
  int n = filtered(idx, MAX_DEVS);
  int r = (y - listY + scroll) / ROW;
  if (r >= 0 && r < n) {
    memcpy(findAddr, dev(idx[r]).addr, 6);
    finding = true;
    follow(findAddr);
  }
}

void drag(int dy) {
  if (!finding) scroll -= dy;
}
void demand(Radio::Demand &d) { d.bluetoothPage = true; }
bool available() { return Settings::get().bluetooth; }

}  // namespace

const Page Pages::bluetooth = {"BT", Ui::Icon::Bluetooth, enter, leave, draw, tap, drag, demand, available, nullptr};
