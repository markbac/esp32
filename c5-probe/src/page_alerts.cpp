/**
 * @file page_alerts.cpp
 * @brief ALERTS tab: everything the detectors raised, newest first.
 *
 * Sources: Wi-Fi monitor (deauth floods, evil twins, Karma, beacon floods,
 * access points disconnecting devices) and Bluetooth (trackers that stay
 * near). Red = attack-like, amber = worth a look, blue = for information.
 */
#include "air_monitor.h"
#include "pages.h"
#include "ui.h"

using namespace Ui;

namespace {

int scroll = 0;
constexpr int ROW = 46;

void enter() { scroll = 0; }

void draw() {
  using namespace AirMonitor;
  const int listY = bodyY(false);
  int n = alertCount();
  if (n == 0) {
    const char *lines[] = {"Watching for:", "deauth / disconnect floods", "evil twins (your name, weaker security)",
                           "Karma access points, beacon floods", "Bluetooth trackers that stay near you"};
    textC(u8g2_font_helvB10_tr, GOOD, CW / 2, listY + 26, "Nothing suspicious");
    for (int i = 0; i < 5; i++) textC(u8g2_font_helvR08_tr, i ? GREY : MID, CW / 2, listY + 52 + i * 14, lines[i]);
  }
  for (int r = 0; r < n; r++) {
    int y = listY + r * ROW - scroll;
    if (y + ROW <= listY || y >= CH) continue;
    const Alert &a = alert(r);
    uint16_t col = a.sev == DANGER ? BAD : a.sev == WARN ? AMBER : ACCENT;
    canvas->fillRect(0, y + 3, 4, ROW - 6, col);
    char ag[16];
    ago(a.at, ag, sizeof ag);
    text(u8g2_font_helvB08_tr, col, 10, y + 12, a.sev == DANGER ? "ALERT" : a.sev == WARN ? "WARNING" : "NOTICE");
    textR(u8g2_font_helvR08_tr, MID, CW - 8, y + 12, ag);
    wrap(u8g2_font_helvR08_tr, a.text, 10, y + 25, CW - 18, 12, WHITE, 2);
    canvas->drawFastHLine(10, y + ROW - 1, CW - 18, DARKER);
  }
  int listH = CH - listY;
  scroll = constrain(scroll, 0, max(0, n * ROW - listH));
  char right[32];
  snprintf(right, sizeof right, "%d  deauths/min %lu", n, (unsigned long)deauthsLastMinute());
  chrome(nullptr, 0, 0, "Alerts", right);
  scrollBar(listY, listH, n * ROW, scroll);
}

void drag(int dy) { scroll -= dy; }

}  // namespace

const Page Pages::alerts = {"ALERTS", Ui::Icon::Alerts, enter, nullptr, draw, nullptr, drag, nullptr, nullptr, nullptr};
void Pages::showAlerts() { scroll = 0; }
