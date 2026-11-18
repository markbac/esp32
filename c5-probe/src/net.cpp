/**
 * @file net.cpp
 * @brief Station management: join, watchdog, rejoin after hopping.
 */
#include "net.h"

#include <WiFi.h>
#include <esp_wifi.h>

#include "air_monitor.h"
#include "settings.h"
#include "wifi_scan.h"
#include "zigbee_scan.h"

namespace Net {

static int reason = 0;
static uint32_t downSince = 0;
static bool wasHopping = false;

static void startJoin() {
  const auto &c = Settings::get();
  if (!c.ssid[0]) return;
  WiFi.begin(c.ssid, c.password[0] ? c.password : nullptr);
}

void begin() {
  WiFi.mode(WIFI_STA);
  WiFi.setBandMode(WIFI_BAND_MODE_AUTO);
  WiFi.setHostname("meshlens-probe");
  WiFi.setAutoReconnect(true);
  // Look at every channel on both bands and join the strongest unit.
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  WiFi.onEvent([](WiFiEvent_t e, WiFiEventInfo_t info) {
    if (e == ARDUINO_EVENT_WIFI_STA_DISCONNECTED && !AirMonitor::hopping()) {
      reason = info.wifi_sta_disconnected.reason;
      Serial.printf("# wifi: disconnected, reason %d\n", reason);
    } else if (e == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
      reason = 0;
      Serial.printf("# wifi: %s, %d dBm\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
    }
  });
  startJoin();
  // No modem sleep: with the radio shared (Bluetooth, 802.15.4, promiscuous
  // monitor) a sleeping probe lost 40-70% of pings and API calls.
  WiFi.setSleep(false);
}

void poll() {
  uint32_t now = millis();
  bool hop = AirMonitor::hopping();
  if (wasHopping && !hop) startJoin();  // channel hopping left the network
  wasHopping = hop;
  if (WiFi.status() == WL_CONNECTED || hop) {
    downSince = 0;
    return;
  }
  if (!downSince) downSince = now;
  else if (now - downSince > 30000 && !ZigbeeScan::running() && !WifiScan::scanning()) {
    Serial.println("# wifi: down for 30 s, reconnecting");
    WiFi.disconnect();
    startJoin();
    downSince = now;
  }
}

void join(const char *ssid, const char *password) {
  Settings::setWifi(ssid, password);
  if (AirMonitor::hopping()) AirMonitor::setHop(false);
  WiFi.disconnect();
  delay(100);
  reason = 0;
  downSince = millis();
  startJoin();
  Serial.printf("# wifi: joining \"%s\"\n", ssid);
}

bool connected() { return WiFi.status() == WL_CONNECTED; }

int channel() {
  wifi_ap_record_t ap = {};
  return connected() && esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.primary : 0;
}

const char *band() {
  int ch = channel();
  return ch == 0 ? "" : ch > 14 ? "5 GHz" : "2.4 GHz";
}

void statusText(char *out, size_t n) {
  const auto &c = Settings::get();
  if (AirMonitor::hopping()) snprintf(out, n, "off the network (hopping)");
  else if (connected()) snprintf(out, n, "%s  %s ch %d", c.ssid, band(), channel());
  else if (!c.ssid[0]) snprintf(out, n, "no network set");
  else if (reason == 15 || reason == 204) snprintf(out, n, "%s: wrong password?", c.ssid);
  else if (reason == 201) snprintf(out, n, "%s: not found", c.ssid);
  else snprintf(out, n, "joining %s...", c.ssid);
}

int lastReason() { return reason; }

}  // namespace Net
