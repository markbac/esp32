/**
 * @file console.cpp
 * @brief Serial command parser.
 */
#include "console.h"

#include <Arduino.h>
#include <WiFi.h>

#include "app.h"
#include "display.h"
#include "net.h"
#include "probe.h"
#include "settings.h"
#include "ui.h"
#include "wifi_scan.h"
#include "zigbee_scan.h"

namespace Console {

static void run(char *line) {
  int x, y, x2;
  if (!strcmp(line, "i")) {
    Serial.printf("# status: wifi %d, ip %s, ch %d, rssi %d, mode %s, rotation %d, uptime %lu s, heap %u (min %u), psram %u, rejoins %lu\n",
                  WiFi.status(), WiFi.localIP().toString().c_str(), Net::channel(), WiFi.RSSI(),
                  Settings::modeName(Settings::get().mode), Ui::rotation, millis() / 1000, ESP.getFreeHeap(),
                  ESP.getMinFreeHeap(), ESP.getFreePsram(), (unsigned long)Net::rejoins());
  } else if (!strcmp(line, "stuck")) {
    Net::pretendStuck();
    Serial.println("# ignoring router replies until the next rejoin");
  } else if (!strcmp(line, "a")) {
    Serial.printf("# accel %.2f %.2f %.2f, rotation %d\n", Probe::env.ax, Probe::env.ay, Probe::env.az, Ui::rotation);
  } else if (!strcmp(line, "s")) {
    WifiScan::requestNow();
  } else if (!strcmp(line, "z")) {
    ZigbeeScan::start();
  } else if (!strcmp(line, "d")) {
    Display::dumpFrame();
  } else if (!strncmp(line, "r ", 2)) {
    if (line[2] == 'a') Settings::setRotation(Settings::Rotation::Auto);
    else {
      int r = (line[2] - '0') & 3;
      Settings::setRotation((Settings::Rotation)r);
      Display::setRotation(r);
    }
  } else if (!strncmp(line, "net ", 4)) {
    char *tab = strchr(line + 4, '\t');
    if (tab) *tab = 0;
    Net::join(line + 4, tab ? tab + 1 : "");
  } else if (!strncmp(line, "mode ", 5)) {
    const char *m = line + 5;
    Settings::setMode(!strcmp(m, "wifi") ? Settings::Mode::WiFi : !strcmp(m, "zigbee") ? Settings::Mode::Zigbee
                                                                                        : Settings::Mode::Both);
    Serial.printf("# mode %s\n", Settings::modeName(Settings::get().mode));
  } else if (sscanf(line, "t %d %d", &x, &y) == 2) {
    Display::wake();
    if (App::press(x, y)) App::release();
    else App::tap(x, y);
  } else if (sscanf(line, "h %d %d", &x, &y) == 2) {
    Display::wake();
    Serial.printf("# hold %s\n", App::hold(x, y) ? "used" : "ignored");
  } else if (sscanf(line, "m %d %d %d", &x, &y, &x2) == 3) {
    Display::wake();
    if (App::press(x, y)) App::slide(x2, y), App::release();
  } else if (sscanf(line, "g %d", &y) == 1) {
    Display::wake();
    App::drag(y);
  } else if (line[0]) {
    Serial.printf("# unknown command: %s\n", line);
  }
}

void poll() {
  static char line[120];
  static size_t len = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c != '\n') {
      if (len < sizeof line - 1) line[len++] = c;
      continue;
    }
    line[len] = 0;
    len = 0;
    run(line);
  }
}

}  // namespace Console
