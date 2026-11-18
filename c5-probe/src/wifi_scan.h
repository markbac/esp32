/**
 * @file wifi_scan.h
 * @brief Wi-Fi scanner for both bands, with a short signal history per access point.
 *
 * Background scans every 3 minutes (for the API and the evil-twin check),
 * every 20 s while NETWORKS is open, and never while something else needs
 * the radio (see radio.h). Scans only while joined: a scan during a connect
 * attempt makes the connect fail.
 */
#pragma once
#include <Arduino.h>

namespace WifiScan {

static constexpr int MAX_APS = 80;  ///< access points kept
static constexpr int HIST = 24;     ///< signal readings kept per access point

/** One access point (BSSID), from scan records. */
struct Ap {
  char ssid[33];
  uint8_t bssid[6];
  uint8_t ch;
  int8_t rssi;         // latest
  uint8_t auth;        // wifi_auth_mode_t
  bool wifi6, wifi4;   // 802.11ax / 802.11n
  uint8_t pairwise, group;  // wifi_cipher_type_t
  uint8_t phy;         // bits: 0 b, 1 g, 2 n, 3 a, 4 ac, 5 ax, 6 long range
  bool wps, ftm;
  uint8_t width;       // MHz: 20, 40, 80, 160
  char country[3];
  bool own;            // same network name as ours
  bool joined;         // the access point we're connected to
  uint32_t lastSeen;   // millis()
  int8_t hist[HIST];   // oldest first; -128 = not seen in that scan
  uint8_t histN;
};

void poll();                  ///< call from loop()
void setFast(bool fast);      ///< NETWORKS open: scan every 20 s
void setPaused(bool paused);  ///< something else needs the radio
void requestNow();            ///< scan as soon as allowed
void abort();                 ///< stop a running scan now (speed tests, Zigbee scans)
bool scanning();

int count();
const Ap &ap(int i);          ///< seen in the last scan first, then strongest first
uint32_t lastScanMs();        ///< millis() of the last completed scan, 0 = none yet
uint32_t scanCount();

/** 2.4 GHz channels used by our own network (bit n = channel n), for Zigbee overlap. */
uint16_t own24Channels();

}  // namespace WifiScan
