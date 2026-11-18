/**
 * @file page_zigbee.cpp
 * @brief ZIGBEE tab: 802.15.4 channel scan (SCAN) and live sniffer (SNIFF).
 *
 * SCAN: energy per channel 11-26 with your 2.4 GHz Wi-Fi overlap shaded, the
 * Zigbee / Thread networks that answered a beacon request, and the best
 * channel. SNIFF: listen on one channel and list the devices talking.
 */
#include <algorithm>

#include "pages.h"
#include "ui.h"
#include "wifi_scan.h"
#include "zigbee_scan.h"

using namespace Ui;
using namespace ZigbeeScan;

namespace {

enum View : uint8_t { SCAN, SNIFF, VIEW_COUNT };
const char *const NAV[] = {"SCAN", "SNIFF"};
View view = SCAN;
int panScroll = 0, nodeScroll = 0;
int sniffPick = 15;      // channel chosen for the sniffer
bool sniffByUi = false;  // stop it when leaving the tab (the API may run its own)
constexpr int NODE_H = 30;

// ---------------------------------------------------------------- SCAN
Rect scanButton() {
  if (landscape()) return {4, CH - 32, 16 * 10 + 6, 28};
  return bottomButton();
}

void drawScan() {
  bool have = scanCount() > 0;
  uint16_t wifi = WifiScan::own24Channels();
  int best = have ? recommend(wifi) : 0;
  const bool land = landscape();
  const int top = bodyY(true) + 2;
  const int cx = land ? 6 : 8, cw = land ? 10 : 14, base = land ? CH - 56 : top + 70;
  const int chartW = 16 * cw;

  // Channel energy chart.
  for (int ch = FIRST_CH; ch <= LAST_CH; ch++)
    if (overlapsWifi(ch, wifi)) canvas->fillRect(cx + (ch - FIRST_CH) * cw, top, cw, base - top, WIFIBAND);
  if (wifi) {  // label the shaded block
    char wl[24] = "Wi-Fi ch";
    for (int w = 1; w <= 14; w++)
      if (wifi & (1 << w)) snprintf(wl + strlen(wl), sizeof wl - strlen(wl), " %d", w);
    int first = -1;
    for (int ch = FIRST_CH; ch <= LAST_CH && first < 0; ch++)
      if (overlapsWifi(ch, wifi)) first = ch;
    if (first > 0) {
      int x = min(cx + (first - FIRST_CH) * cw + 2, cx + chartW - textW(u8g2_font_helvR08_tr, wl));
      text(u8g2_font_helvR08_tr, ACCENT, x, top + 10, wl);
    }
  }
  int span = base - top - 14;
  for (int lvl : {-90, -70, -50}) {
    int y = base - (lvl + 100) * span / 60;
    for (int x = cx; x < cx + chartW; x += 3) canvas->drawPixel(x, y, DARK);
  }
  for (int ch = FIRST_CH; ch <= LAST_CH; ch++) {
    const Channel &c = channel(ch);
    int x = cx + (ch - FIRST_CH) * cw;
    if ((have || (running() && ch < progressChannel())) && c.energyAvg > -128) {
      int e = constrain((int)c.energyAvg, -100, -40), m = constrain((int)c.energyMax, -100, -40);
      int hAvg = (e + 100) * span / 60, hMax = (m + 100) * span / 60;
      canvas->fillRect(x + 2, base - hAvg, cw - 4, max(hAvg, 1), e < -85 ? GOOD : e < -70 ? AMBER : BAD);
      canvas->drawFastHLine(x + 2, base - hMax, cw - 4, WHITE);  // peak
    }
    if (running() && ch == progressChannel()) canvas->drawRect(x + 1, top, cw - 2, base - top, WHITE);
    int dots = 0;  // networks on this channel
    for (int i = 0; i < panCount() && dots < 3; i++)
      if (pan(i).channel == ch) {
        canvas->fillCircle(x + cw / 2, top + 18 + dots * 7, land ? 2 : 3, pan(i).kind == THREAD ? THR : ZB);
        dots++;
      }
    char num[4];
    snprintf(num, sizeof num, "%d", ch);
    if (!land || ch % 2 == 1 || ch == best) textC(u8g2_font_5x7_tr, ch == best ? GOOD : GREY, x + cw / 2, base + 10, num);
    if (ch == best) canvas->fillTriangle(x + cw / 2, base + 13, x + cw / 2 - 4, base + 19, x + cw / 2 + 4, base + 19, GOOD);
  }
  canvas->drawFastHLine(cx, base, chartW, MID);

  // Network list: below the chart (portrait) or beside it (landscape).
  int lx = land ? cx + chartW + 8 : 6, lw = land ? CW - lx - 4 : CW - 12;
  int ly0 = land ? top : base + 24, ly1 = land ? CH - 4 : CH - 40, rowH = land ? 28 : 26;
  if (!have && !running()) {
    const char *lines[] = {"Measures each channel and", "asks for beacons: lists", "Zigbee and Thread networks.",
                           "About 6 seconds."};
    for (int i = 0; i < 4; i++) text(u8g2_font_helvR08_tr, GREY, lx + 2, ly0 + 12 + i * 13, lines[i]);
  } else if (have) {
    int maxScroll = max(0, panCount() * rowH - (ly1 - ly0));
    panScroll = constrain(panScroll, 0, maxScroll);
    if (panCount() == 0) text(u8g2_font_helvR08_tr, GREY, lx + 2, ly0 + 14, "No networks answered.");
    for (int i = 0; i < panCount(); i++) {
      int ry = ly0 + i * rowH - panScroll;
      if (ry < ly0 - 1 || ry + rowH > ly1 + 1) continue;
      const Pan &p = pan(i);
      bool clash = overlapsWifi(p.channel, wifi);
      canvas->fillRect(lx, ry + 4, 3, rowH - 8, p.kind == THREAD ? THR : p.kind == ZIGBEE ? ZB : GREY);
      char l1[48], l2[64], f[48];
      const char *kind = p.kind == ZIGBEE ? "Zigbee" : p.kind == THREAD ? "Thread" : "802.15.4";
      if (p.kind == THREAD && p.name[0]) snprintf(l1, sizeof l1, "Thread \"%s\"", p.name);
      else snprintf(l1, sizeof l1, "%s  %04X", kind, p.panId);
      fit(u8g2_font_helvB08_tr, l1, lw - 10, f, sizeof f);
      text(u8g2_font_helvB08_tr, WHITE, lx + 8, ry + 12, f);
      snprintf(l2, sizeof l2, "ch %d  %d dBm%s%s", p.channel, p.rssi, p.permitJoin ? "  JOIN OPEN" : "",
               clash && !land ? "  clashes with Wi-Fi" : "");
      fit(u8g2_font_helvR08_tr, l2, lw - 10, f, sizeof f);
      text(u8g2_font_helvR08_tr, clash ? BAD : p.permitJoin ? AMBER : GREY, lx + 8, ry + 23, f);
      if (!land && p.beacon) {
        char rb[16];
        snprintf(rb, sizeof rb, "%d router%s", p.beacons, p.beacons == 1 ? "" : "s");
        textR(u8g2_font_helvR08_tr, MID, CW - 8, ry + 12, rb);
      }
    }
    if (panCount() * rowH > ly1 - ly0 && panScroll < maxScroll) textR(u8g2_font_5x7_tr, MID, lx + lw, ly1 + 1, "drag for more");
  }
  Rect sr = scanButton();
  if (lastError()[0]) text(u8g2_font_helvR08_tr, BAD, 8, sr.y - 6, lastError());
  button(sr, running() ? "SCANNING..." : have ? "SCAN AGAIN" : "SCAN", false, !running());
  if (running()) canvas->fillRect(sr.x + 6, sr.y + sr.h - 5, (sr.w - 12) * (progressChannel() - FIRST_CH) / NCH, 2, ZB);

  char right[40] = "";
  char ag[16];
  if (running()) snprintf(right, sizeof right, "scanning ch %d", progressChannel());
  else if (have) {
    ago(lastScanMs(), ag, sizeof ag);
    snprintf(right, sizeof right, "best ch %d  %s", best, ag);
  }
  subnav(NAV, VIEW_COUNT, view);
  header(headerY(true), "Zigbee / Thread", right);
}

// ---------------------------------------------------------------- SNIFF
int controlsY() { return bodyY(true); }
Rect prevRect() { return {6, controlsY(), 34, 26}; }
Rect nextRect() { return {96, controlsY(), 34, 26}; }
Rect runRect() { return {136, controlsY(), CW - 142, 26}; }
int nodesY() { return controlsY() + 46; }

void drawSniff() {
  char buf[80], f[80];
  int n = nodeCount();
  int idx[MAX_NODES];
  for (int i = 0; i < n; i++) idx[i] = i;
  std::sort(idx, idx + n, [](int a, int b) { return node(a).lastSeen > node(b).lastSeen; });  // most recent first
  const int listY = nodesY(), listH = CH - listY;
  nodeScroll = constrain(nodeScroll, 0, max(0, n * NODE_H - listH));
  for (int r = 0; r < n; r++) {
    int y = listY + r * NODE_H - nodeScroll;
    if (y + NODE_H <= listY || y >= CH) continue;
    const Node &nd = node(idx[r]);
    char a[24], l2[80], ag[16], role[24], rs[8];
    if (nd.ext)
      snprintf(a, sizeof a, "%02X%02X:%02X%02X:%02X%02X:%02X%02X", nd.addr[0], nd.addr[1], nd.addr[2], nd.addr[3],
               nd.addr[4], nd.addr[5], nd.addr[6], nd.addr[7]);
    else snprintf(a, sizeof a, "0x%02X%02X", nd.addr[0], nd.addr[1]);
    bool coord = !nd.ext && nd.addr[0] == 0 && nd.addr[1] == 0;
    canvas->fillRect(0, y + 3, 3, NODE_H - 6, nd.secured ? THR : ZB);
    text(u8g2_font_helvB08_tr, WHITE, 8, y + 12, a);
    snprintf(role, sizeof role, "%s%s", coord ? "coordinator" : nd.beacons ? "router" : "", nd.secured ? " Thread" : "");
    textR(u8g2_font_helvR08_tr, coord || nd.beacons ? GOOD : MID, CW - 46, y + 12, role);
    snprintf(rs, sizeof rs, "%d", nd.rssi);
    textR(u8g2_font_helvB08_tr, rssiCol(nd.rssi), CW - 8, y + 12, rs);
    ago(nd.lastSeen, ag, sizeof ag);
    snprintf(l2, sizeof l2, "PAN %04X  %lu frames (%lu data, %lu cmd)  %s", nd.pan, (unsigned long)nd.frames,
             (unsigned long)nd.data, (unsigned long)nd.cmds, ag);
    fit(u8g2_font_helvR08_tr, l2, CW - 14, f, sizeof f);
    text(u8g2_font_helvR08_tr, GREY, 8, y + 25, f);
  }
  if (n == 0 && !sniffing()) empty(listY, "Pick a channel, then LISTEN", "Lists the devices talking on it");

  // Controls above the scrolled rows.
  bool on = sniffing();
  canvas->fillRect(0, 0, CW, listY - 2, BLACK);
  subnav(NAV, VIEW_COUNT, view);
  snprintf(buf, sizeof buf, "%.1f frames/s", sniffRate());
  header(headerY(true), "Zigbee sniffer", on ? buf : nullptr);
  button(prevRect(), "<");
  button(nextRect(), ">");
  snprintf(buf, sizeof buf, "ch %d", sniffPick);
  textC(u8g2_font_helvB10_tr, overlapsWifi(sniffPick, WifiScan::own24Channels()) ? AMBER : WHITE, 68, controlsY() + 18, buf);
  button(runRect(), on ? "STOP" : "LISTEN", on);
  if (on) snprintf(buf, sizeof buf, "%lu frames  %d devices%s", (unsigned long)sniffFrames(), n, focused() ? "" : "  (Wi-Fi slowed)");
  else snprintf(buf, sizeof buf, n ? "stopped - %d devices heard" : "Wi-Fi is slower while listening (Both mode)", n);
  fit(u8g2_font_helvR08_tr, buf, CW - 12, f, sizeof f);
  text(u8g2_font_helvR08_tr, on ? GOOD : GREY, 6, controlsY() + 40, f);
  scrollBar(listY, listH, n * NODE_H, nodeScroll);
}

void stopUiSniff() {
  if (sniffByUi && sniffing()) sniffStop();
  sniffByUi = false;
}

// ---------------------------------------------------------------- page callbacks
void enter() {
  view = SCAN;
  if (!running() && !sniffing() && (scanCount() == 0 || millis() - lastScanMs() > 120000)) start();
}
void leave() { stopUiSniff(); }
void draw() { view == SCAN ? drawScan() : drawSniff(); }

void tap(int x, int y) {
  for (int i = 0; i < VIEW_COUNT; i++)
    if (navRect(i, VIEW_COUNT).hit(x, y)) {
      if (i == SNIFF && view != SNIFF && panCount()) sniffPick = pan(0).channel;  // strongest network found
      if (i == SCAN) stopUiSniff();
      view = (View)i;
      return;
    }
  if (view == SCAN) {
    if (scanButton().hit(x, y) && !running()) start();
    return;
  }
  if (prevRect().hit(x, y) || nextRect().hit(x, y)) {
    sniffPick += prevRect().hit(x, y) ? -1 : 1;
    if (sniffPick < FIRST_CH) sniffPick = LAST_CH;
    if (sniffPick > LAST_CH) sniffPick = FIRST_CH;
    if (sniffing()) sniffStart(sniffPick);  // retune
  } else if (runRect().hit(x, y)) {
    if (sniffing()) stopUiSniff();
    else {  // queued if a channel scan is still running
      sniffStart(sniffPick);
      sniffByUi = true;
      nodeScroll = 0;
    }
  }
}

void drag(int dy) {
  if (view == SNIFF) nodeScroll -= dy;
  else panScroll -= dy;
}

bool available() { return Radio::zigbeeAllowed(); }

}  // namespace

const Page Pages::zigbee = {"ZIGBEE", Ui::Icon::Zigbee, enter, leave, draw, tap, drag, nullptr, available, nullptr};
