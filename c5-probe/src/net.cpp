/**
 * @file net.cpp
 * @brief Station management: join, watchdogs, rejoin after hopping.
 */
#include "net.h"

#include <WiFi.h>
#include <esp_wifi.h>
#include <ping/ping_sock.h>

#include "air_monitor.h"
#include "link_watch.h"
#include "settings.h"
#include "wifi_scan.h"
#include "zigbee_scan.h"

namespace Net {

static int reason = 0;
static uint32_t downSince = 0;
static bool wasHopping = false;

// Pings the router for as long as we're joined, to notice a radio that has
// stopped sending while still "connected" (see link_watch.h).
static constexpr uint32_t PING_EVERY_MS = 5000;
static LinkWatch watch;
static esp_ping_handle_t pinger = nullptr;
static volatile bool answered = false;
static bool pretend = false;
static uint32_t rejoinCount = 0;

static void startJoin() {
  const auto &c = Settings::get();
  if (!c.ssid[0]) return;
  WiFi.begin(c.ssid, c.password[0] ? c.password : nullptr);
}

static void startPings() {
  IPAddress gw = WiFi.gatewayIP();
  if (gw == IPAddress(0, 0, 0, 0)) return;
  esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
  IP_ADDR4(&cfg.target_addr, gw[0], gw[1], gw[2], gw[3]);
  cfg.count = ESP_PING_COUNT_INFINITE;
  cfg.interval_ms = PING_EVERY_MS;
  esp_ping_callbacks_t cbs = {};
  cbs.on_ping_success = [](esp_ping_handle_t, void *) { answered = true; };
  if (esp_ping_new_session(&cfg, &cbs, &pinger) != ESP_OK) {
    pinger = nullptr;
    return;
  }
  esp_ping_start(pinger);
}

static void stopPings() {
  if (!pinger) return;
  esp_ping_stop(pinger);
  esp_ping_delete_session(pinger);
  pinger = nullptr;
}

/** Leave and rejoin if nothing has come back from the router for a while. */
static void checkLink(uint32_t now) {
  bool up = WiFi.status() == WL_CONNECTED && !AirMonitor::hopping();
  static uint32_t triedAt = 0;
  if (!up) stopPings();
  else if (!pinger && now - triedAt > 1000) {
    triedAt = now;
    startPings();
  }
  if (answered) {
    answered = false;
    if (up && !pretend) watch.heard(now);
  }
  // No pings running means no evidence either way.
  if (!watch.stuck(now, !up || !pinger || WifiScan::scanning() || ZigbeeScan::running())) return;
  rejoinCount++;
  pretend = false;
  Serial.printf("# wifi: joined but the router is silent, rejoining (%lu since start)\n", (unsigned long)rejoinCount);
  stopPings();
  WiFi.disconnect();
  delay(100);
  startJoin();
  downSince = now;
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
  checkLink(now);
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
uint32_t rejoins() { return rejoinCount; }
void pretendStuck() { pretend = true; }

}  // namespace Net
