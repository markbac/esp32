#include "wifi_scan.h"

#include <WiFi.h>
#include <algorithm>
#include <esp_wifi.h>

namespace WifiScan {

static constexpr uint32_t SLOW_MS = 180000, FAST_MS = 20000, FIRST_MS = 8000;

static Ap aps[MAX_APS];
static int n = 0;
static bool fast = false, paused = false, running = false, wanted = false;
static uint32_t started = 0, lastDone = 0, scans = 0;

static int find(const uint8_t *bssid) {
  for (int i = 0; i < n; i++)
    if (memcmp(aps[i].bssid, bssid, 6) == 0) return i;
  return -1;
}

static void start() {
  if (WiFi.scanNetworks(true, true) == WIFI_SCAN_FAILED) return;
  running = true;
  wanted = false;
  started = millis();
}

static void finish(int found) {
  running = false;
  bool up = WiFi.status() == WL_CONNECTED;
  String mySsid = up ? WiFi.SSID() : "";
  uint8_t myBssid[6] = {};
  if (up) memcpy(myBssid, WiFi.BSSID(), 6);
  uint32_t now = millis();

  bool seen[MAX_APS] = {};
  for (int i = 0; i < found; i++) {
    const uint8_t *b = WiFi.BSSID(i);
    int k = find(b);
    if (k < 0) {
      if (n >= MAX_APS) {  // replace the one seen longest ago
        k = 0;
        for (int j = 1; j < n; j++)
          if (aps[j].lastSeen < aps[k].lastSeen) k = j;
      } else {
        k = n++;
      }
      memset(&aps[k], 0, sizeof aps[k]);
      memcpy(aps[k].bssid, b, 6);
    }
    Ap &a = aps[k];
    strlcpy(a.ssid, WiFi.SSID(i).c_str(), sizeof a.ssid);
    a.ch = WiFi.channel(i);
    a.rssi = WiFi.RSSI(i);
    a.auth = WiFi.encryptionType(i);
    auto *rec = (wifi_ap_record_t *)WiFi.getScanInfoByIndex(i);
    if (rec) {
      a.wifi6 = rec->phy_11ax;
      a.wifi4 = rec->phy_11n;
      a.pairwise = rec->pairwise_cipher;
      a.group = rec->group_cipher;
      a.phy = rec->phy_11b | rec->phy_11g << 1 | rec->phy_11n << 2 | rec->phy_11a << 3 | rec->phy_11ac << 4 |
              rec->phy_11ax << 5 | rec->phy_lr << 6;
      a.wps = rec->wps;
      a.ftm = rec->ftm_responder;
      switch (rec->bandwidth) {
        case WIFI_BW20: a.width = 20; break;
        case WIFI_BW40: a.width = 40; break;
        case WIFI_BW80: a.width = 80; break;
        case WIFI_BW160:
        case WIFI_BW80_BW80: a.width = 160; break;
        default: a.width = rec->second != WIFI_SECOND_CHAN_NONE ? 40 : 20; break;
      }
      memcpy(a.country, rec->country.cc, 2);
      a.country[2] = 0;
    }
    a.lastSeen = now;
    seen[k] = true;
  }
  WiFi.scanDelete();

  // History, own network, and forget access points not seen for 15 minutes.
  for (int i = 0; i < n; i++) {
    Ap &a = aps[i];
    if (a.histN == HIST) memmove(a.hist, a.hist + 1, HIST - 1);
    else a.histN++;
    a.hist[a.histN - 1] = seen[i] ? a.rssi : -128;
    a.own = a.ssid[0] && mySsid.length() && mySsid == a.ssid;
    a.joined = up && memcmp(a.bssid, myBssid, 6) == 0;
  }
  int w = 0;
  for (int i = 0; i < n; i++)
    if (now - aps[i].lastSeen < 900000) aps[w++] = aps[i];
  n = w;
  // Seen in the latest scan first, then strongest first.
  std::sort(aps, aps + n, [now](const Ap &a, const Ap &b) {
    bool sa = now - a.lastSeen < 1000, sb = now - b.lastSeen < 1000;
    if (sa != sb) return sa;
    return a.rssi > b.rssi;
  });
  lastDone = now;
  scans++;
  Serial.printf("# wifi scan: %d access points in %lu ms (%d kept)\n", found, now - started, n);
}

void poll() {
  if (running) {
    int r = WiFi.scanComplete();
    if (r == WIFI_SCAN_RUNNING) {
      if (millis() - started > 20000) {  // stuck
        WiFi.scanDelete();
        running = false;
      }
      return;
    }
    if (r < 0) running = false;
    else finish(r);
    return;
  }
  if (paused) return;
  uint32_t now = millis();
  // A scan while the station is (re)connecting makes the connect fail (no AP
  // found), so only scan when connected, or after 2 minutes without Wi-Fi.
  static uint32_t downSince = 0;
  if (WiFi.status() == WL_CONNECTED) downSince = 0;
  else {
    if (!downSince) downSince = now;
    if (now - downSince < 120000) return;
  }
  uint32_t every = fast ? FAST_MS : SLOW_MS;
  if (wanted || (lastDone == 0 && now > FIRST_MS) || (lastDone && now - lastDone > every)) start();
}

void setFast(bool f) {
  if (f && !fast && (lastDone == 0 || millis() - lastDone > FAST_MS)) wanted = true;
  fast = f;
}
void setPaused(bool p) { paused = p; }
void requestNow() { wanted = true; }
void abort() {
  if (!running) return;
  esp_wifi_scan_stop();
  WiFi.scanDelete();
  running = false;
  lastDone = lastDone ? millis() : 0;  // try again after the usual interval
}
bool scanning() { return running; }
int count() { return n; }
const Ap &ap(int i) { return aps[i]; }
uint32_t lastScanMs() { return lastDone; }
uint32_t scanCount() { return scans; }

uint16_t own24Channels() {
  uint16_t mask = 0;
  for (int i = 0; i < n; i++)
    if (aps[i].own && aps[i].ch >= 1 && aps[i].ch <= 14) mask |= 1 << aps[i].ch;
  wifi_ap_record_t ap = {};
  if (WiFi.status() == WL_CONNECTED && esp_wifi_sta_get_ap_info(&ap) == ESP_OK && ap.primary <= 14)
    mask |= 1 << ap.primary;
  return mask;
}

}  // namespace WifiScan
