/**
 * @file air_monitor.h
 * @brief Wi-Fi air monitor: promiscuous mode, 802.11 headers only.
 *
 * While joined it listens on your network's channel; HOP mode leaves the
 * network for up to 3 minutes and visits every 2.4 and 5 GHz channel.
 *
 * | Table   | What                                                                |
 * |---------|---------------------------------------------------------------------|
 * | Clients | stations seen sending to / receiving from an access point           |
 * | Probers | devices asking for networks by name (probe requests)                |
 * | Bss     | per access point, from beacons: key management (PSK, SAE, 802.1X, OWE, FT...), ciphers, PMF, WPS; hidden names learned from probe responses and association requests |
 * | Alerts  | deauth / disassoc floods (unprotected frames only), evil twins (your name, weaker security), Karma (one AP answering for many names), beacon floods; raise() for other modules |
 *
 * Payloads are encrypted and never read; only headers and the unencrypted
 * information elements of management frames.
 */
#pragma once
#include <Arduino.h>

namespace AirMonitor {

static constexpr int MAX_CLIENTS = 96, MAX_PROBERS = 64, PROBE_SSIDS = 6, MAX_BSS = 96, MAX_ALERTS = 24;

struct Client {
  uint8_t mac[6];
  uint8_t bssid[6];      // access point it talks to (zeros = unknown / only probing)
  int8_t rssi;           // from frames it sent
  uint8_t channel;
  uint32_t frames, bytes;
  uint32_t firstSeen, lastSeen;  // millis()
  bool randomMac;        // locally administered (privacy) address
};

struct Prober {
  uint8_t mac[6];
  int8_t rssi;
  uint16_t count;
  uint8_t nSsids;
  bool wildcard;         // also sent "any network" probes
  bool randomMac;
  char ssids[PROBE_SSIDS][33];
  uint32_t lastSeen;
};

// AKM suite bits (RSN / WPA)
enum : uint16_t {
  AKM_8021X = 1 << 0, AKM_PSK = 1 << 1, AKM_FT_8021X = 1 << 2, AKM_FT_PSK = 1 << 3,
  AKM_8021X_SHA256 = 1 << 4, AKM_PSK_SHA256 = 1 << 5, AKM_SAE = 1 << 6, AKM_FT_SAE = 1 << 7,
  AKM_OWE = 1 << 8, AKM_SUITEB = 1 << 9, AKM_SAE_EXT = 1 << 10, AKM_OTHER = 1 << 15,
};

struct Bss {
  uint8_t bssid[6];
  char ssid[33];          // from beacon ("" = hidden)
  char revealed[33];      // hidden name learned from probe response / association
  bool hidden;
  bool rsn, wpa1, wps;
  uint16_t akm;           // AKM_* bits
  uint8_t pairwise;       // cipher bits: 1 TKIP, 2 CCMP, 4 GCMP, 8 GCMP-256, 16 CCMP-256
  uint8_t group;
  bool pmfRequired, pmfCapable;
  uint16_t beaconInterval;
  uint8_t channel;
  int8_t rssi;
  uint8_t probeRespNames; // distinct names it answered for (Karma check)
  uint32_t lastSeen;
};

enum Severity : uint8_t { INFO, WARN, DANGER };
struct Alert {
  uint32_t at;            // millis()
  time_t wall;            // 0 if clock not set
  Severity sev;
  char text[72];
};

void begin();
void poll();              // from loop(): hop timing, alert windows
void setEnabled(bool on); // off during speed tests
void setHop(bool on);     // leave the network and visit every channel
bool hopping();
int hopChannel();
uint32_t hopLeftMs();

int clientCount();
const Client &client(int i);   // most recently seen first
int proberCount();
const Prober &prober(int i);
int bssCount();
const Bss *bssFor(const uint8_t *bssid);  // nullptr if never heard
const Bss &bss(int i);
int clientsOf(const uint8_t *bssid);
const char *revealedSsid(const uint8_t *bssid);  // "" if unknown

int alertCount();
const Alert &alert(int i);     // newest first
uint32_t alertSerial();        // increments on every new alert
void raise(Severity sev, const char *fmt, ...);  // alerts from other modules (BLE trackers)
uint32_t framesSeen();
uint32_t deauthsLastMinute();

const char *akmText(uint16_t akm, char *out, size_t n);
const char *cipherText(uint8_t c, char *out, size_t n);

}  // namespace AirMonitor
