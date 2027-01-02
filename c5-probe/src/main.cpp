/**
 * @file main.cpp
 * @brief MeshLens portable probe for the Waveshare ESP32-C5-Touch-LCD-2.8.
 *
 * Start-up order and the main loop. Everything else lives in modules:
 *
 * | Layer      | Modules                                                          |
 * |------------|------------------------------------------------------------------|
 * | Hardware   | board (LCD, touch, IO expander, IMU, climate, battery)           |
 * | Platform   | settings (NVS), net (station), sensors, display, input, console  |
 * | Radios     | wifi_scan, air_monitor, ble_scan, zigbee_scan, radio (policy)    |
 * | Service    | probe (MeshLens identity, discovery, HTTP API)                   |
 * | UI         | ui (drawing kit), keyboard, app (tabs, banner), page_* (6 tabs)  |
 *
 * See README.md for the screens, the API and the build.
 */
#include <Arduino.h>
#include <time.h>
#include <wifi_diag.h>

#include "air_monitor.h"
#include "app.h"
#include "ble_scan.h"
#include "board.h"
#include "console.h"
#include "desk.h"
#include "display.h"
#include "input.h"
#include "net.h"
#include "probe.h"
#include "sensors.h"
#include "settings.h"
#include "wifi_scan.h"
#include "zigbee_scan.h"

static const char *POSIX_TZ = "GMT0BST,M3.5.0/1,M10.5.0";  // UK

static const FleetConfig fleet = {
    nullptr, nullptr, "C5 display", ESPFLEET_MARKER("c5-probe", PROBE_VERSION),
    [](int percent) { App::message("Updating", (String(percent) + "%").c_str()); },
    [](const char *title, const char *text) {
      App::message(title, text);
      delay(2500);  // long enough to read
    },
    App::joinCode, "c5-display"};

void setup() {
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);  // never block when no PC has the port open
  delay(300);
  Serial.printf("# %s, PSRAM %u KB\n", Probe::FIRMWARE, (unsigned)(ESP.getPsramSize() / 1024));

  fleet_check_crash(fleet);
  Settings::begin();
  Board::begin();
  Display::begin();  // splash while the radios start
  WifiDiag::setPageDots(false);

  // Radio start order matters on the C5: 802.15.4 is enabled (then put to
  // sleep) right after Wi-Fi starts and is never disabled; see zigbee_scan.h.
  Net::begin();
  ZigbeeScan::begin();
  configTzTime(POSIX_TZ, "pool.ntp.org");
  AirMonitor::begin();
  BleScan::begin();
  Probe::begin();
  fleet_status([](JsonObject s) {
    if (!isnan(Probe::env.tempC)) s["temperature_c"] = lroundf(Probe::env.tempC * 10) / 10.0;
    if (!isnan(Probe::env.rh)) s["humidity"] = lroundf(Probe::env.rh);
    s["in_meshlens"] = Probe::adopted();
    s["wifi_rejoins"] = Net::rejoins();
  });
  fleet_begin();
  fleet_serve(Probe::answer);

  Desk::begin();

  App::begin();
  Serial.printf("# ready: heap %u, psram %u\n", ESP.getFreeHeap(), ESP.getFreePsram());
}

void loop() {
  fleet_loop();
  Console::poll();
  Input::poll();
  Sensors::poll();
  Display::poll();
  Net::poll();
  App::poll();  // radio policy first, then draws

  WifiScan::poll();
  WifiDiag::poll();
  AirMonitor::poll();
  BleScan::poll();
  Probe::poll();
  delay(2);
}
