#include "air_monitor.h"

#include <WiFi.h>
#include <algorithm>
#include <esp_heap_caps.h>
#include <esp_wifi.h>
#include <time.h>

#include "wifi_scan.h"

namespace AirMonitor {

static Client *clients = nullptr;
static Prober *probers = nullptr;
static Bss *bsss = nullptr;
static uint32_t (*respHash)[8] = nullptr;  // per BSS: names answered in probe responses
static Alert alerts[MAX_ALERTS];
static int nClients = 0, nProbers = 0, nBss = 0, nAlerts = 0;
static uint32_t alertSer = 0, frames = 0;
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static bool enabled = false, promisc = false;

// Deauth / disassoc window
static uint16_t deauthWin = 0, deauthBcastWin = 0;
static uint8_t deauthSrc[6], deauthDst[6];
static uint16_t deauthReason = 0;
static uint32_t deauthMinute[6] = {};  // 10 s buckets for "last minute"
static uint16_t newBssWin = 0;

// Hop mode
static bool hop = false;
static int hopIdx = 0;
static uint32_t hopAt = 0, hopStarted = 0;
static constexpr uint32_t HOP_FOR_MS = 180000;
static const uint8_t HOP_CH[] = {1,  2,  3,  4,  5,  6,  7,  8,  9,  10,  11,  12,  13,  36,  40,  44,  48,  52, 56,
                                 60, 64, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144, 149, 153, 157, 161, 165};

static inline bool macEq(const uint8_t *a, const uint8_t *b) { return memcmp(a, b, 6) == 0; }
static inline bool isGroup(const uint8_t *m) { return m[0] & 1; }
static inline bool isZero(const uint8_t *m) { return !(m[0] | m[1] | m[2] | m[3] | m[4] | m[5]); }
static uint32_t hashStr(const uint8_t *s, int n) {
  uint32_t h = 2166136261u;
  for (int i = 0; i < n; i++) h = (h ^ s[i]) * 16777619u;
  return h | 1;
}

// ------------------------------------------------------------------ alerts
static uint32_t lastAlertOfKind[6] = {};
static void addAlert(Severity sev, int kind, uint32_t minGapMs, const char *fmt, ...) {
  uint32_t now = millis();
  if (lastAlertOfKind[kind] && now - lastAlertOfKind[kind] < minGapMs) return;
  lastAlertOfKind[kind] = now;
  Alert a;
  a.at = now;
  a.wall = time(nullptr) > 1700000000 ? time(nullptr) : 0;
  a.sev = sev;
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(a.text, sizeof a.text, fmt, ap);
  va_end(ap);
  portENTER_CRITICAL(&mux);
  memmove(alerts + 1, alerts, sizeof(Alert) * (MAX_ALERTS - 1));
  alerts[0] = a;
  if (nAlerts < MAX_ALERTS) nAlerts++;
  alertSer++;
  portEXIT_CRITICAL(&mux);
  Serial.printf("# ALERT: %s\n", a.text);
}

// ------------------------------------------------------------------ tables (called with mux held)
static Bss *bssGet(const uint8_t *bssid, bool create) {
  for (int i = 0; i < nBss; i++)
    if (macEq(bsss[i].bssid, bssid)) return &bsss[i];
  if (!create) return nullptr;
  int k;
  if (nBss < MAX_BSS) k = nBss++;
  else {
    k = 0;
    for (int i = 1; i < nBss; i++)
      if (bsss[i].lastSeen < bsss[k].lastSeen) k = i;
  }
  memset(&bsss[k], 0, sizeof(Bss));
  memset(respHash[k], 0, sizeof respHash[k]);
  memcpy(bsss[k].bssid, bssid, 6);
  newBssWin++;
  return &bsss[k];
}

static bool isAp(const uint8_t *mac) {
  for (int i = 0; i < nBss; i++)
    if (macEq(bsss[i].bssid, mac)) return true;
  return false;
}

static Client *clientGet(const uint8_t *mac) {
  for (int i = 0; i < nClients; i++)
    if (macEq(clients[i].mac, mac)) return &clients[i];
  int k;
  if (nClients < MAX_CLIENTS) k = nClients++;
  else {
    k = 0;
    for (int i = 1; i < nClients; i++)
      if (clients[i].lastSeen < clients[k].lastSeen) k = i;
  }
  memset(&clients[k], 0, sizeof(Client));
  memcpy(clients[k].mac, mac, 6);
  clients[k].firstSeen = millis();
  clients[k].randomMac = mac[0] & 0x02;
  return &clients[k];
}

static Prober *proberGet(const uint8_t *mac) {
  for (int i = 0; i < nProbers; i++)
    if (macEq(probers[i].mac, mac)) return &probers[i];
  int k;
  if (nProbers < MAX_PROBERS) k = nProbers++;
  else {
    k = 0;
    for (int i = 1; i < nProbers; i++)
      if (probers[i].lastSeen < probers[k].lastSeen) k = i;
  }
  memset(&probers[k], 0, sizeof(Prober));
  memcpy(probers[k].mac, mac, 6);
  probers[k].randomMac = mac[0] & 0x02;
  return &probers[k];
}

// ------------------------------------------------------------------ information elements
static uint8_t cipherBit(const uint8_t *s) {
  switch (s[3]) {
    case 2: return 1;    // TKIP
    case 4: return 2;    // CCMP-128
    case 8: return 4;    // GCMP-128
    case 9: return 8;    // GCMP-256
    case 10: return 16;  // CCMP-256
    default: return 0;
  }
}
static uint16_t akmBit(const uint8_t *s, bool wpa1) {
  if (wpa1) return s[3] == 1 ? AKM_8021X : s[3] == 2 ? AKM_PSK : AKM_OTHER;
  switch (s[3]) {
    case 1: return AKM_8021X;
    case 2: return AKM_PSK;
    case 3: return AKM_FT_8021X;
    case 4: return AKM_FT_PSK;
    case 5: return AKM_8021X_SHA256;
    case 6: return AKM_PSK_SHA256;
    case 8: return AKM_SAE;
    case 9: return AKM_FT_SAE;
    case 11:
    case 12: return AKM_SUITEB;
    case 18: return AKM_OWE;
    case 24:
    case 25: return AKM_SAE_EXT;
    default: return AKM_OTHER;
  }
}

// RSN (wpa1 = false) or WPA vendor IE body (after OUI+type).
static void parseRsn(Bss &b, const uint8_t *d, int len, bool wpa1) {
  int p = 2;  // version
  if (p + 4 <= len) b.group |= cipherBit(d + p), p += 4;
  if (p + 2 > len) return;
  int n = d[p] | (d[p + 1] << 8);
  p += 2;
  for (int i = 0; i < n && p + 4 <= len; i++, p += 4) b.pairwise |= cipherBit(d + p);
  if (p + 2 > len) return;
  n = d[p] | (d[p + 1] << 8);
  p += 2;
  for (int i = 0; i < n && p + 4 <= len; i++, p += 4) b.akm |= akmBit(d + p, wpa1);
  if (!wpa1 && p + 2 <= len) {
    uint16_t caps = d[p] | (d[p + 1] << 8);
    b.pmfRequired = caps & (1 << 6);
    b.pmfCapable = caps & (1 << 7);
  }
}

// Walk IEs; returns the SSID (pointer + length) if present.
static void parseIes(const uint8_t *ie, int len, Bss *b, const uint8_t **ssid, int *ssidLen) {
  int p = 0;
  *ssid = nullptr;
  *ssidLen = -1;
  while (p + 2 <= len) {
    uint8_t id = ie[p], l = ie[p + 1];
    const uint8_t *d = ie + p + 2;
    if (p + 2 + l > len) break;
    if (id == 0) {
      *ssid = d;
      *ssidLen = l;
    } else if (b && id == 48) {
      b->rsn = true;
      b->akm = 0, b->pairwise = 0, b->group = 0;
      parseRsn(*b, d, l, false);
    } else if (b && id == 221 && l >= 4 && d[0] == 0x00 && d[1] == 0x50 && d[2] == 0xF2) {
      if (d[3] == 1) {
        b->wpa1 = true;
        parseRsn(*b, d + 4, l - 4, true);
      } else if (d[3] == 4) {
        b->wps = true;
      }
    }
    p += 2 + l;
  }
}

static bool ssidReal(const uint8_t *s, int n) {
  if (!s || n <= 0) return false;
  for (int i = 0; i < n; i++)
    if (s[i]) return true;  // hidden networks often send zeros
  return false;
}

// ------------------------------------------------------------------ frame handler
static void onFrame(void *buf, wifi_promiscuous_pkt_type_t type) {
  if (!enabled) return;
  auto *pkt = (wifi_promiscuous_pkt_t *)buf;
  int len = pkt->rx_ctrl.sig_len - 4;  // without FCS
  const uint8_t *f = pkt->payload;
  if (len < 24) return;
  int8_t rssi = pkt->rx_ctrl.rssi;
  uint8_t ch = pkt->rx_ctrl.channel;
  uint8_t fc0 = f[0], fc1 = f[1];
  uint8_t ftype = (fc0 >> 2) & 3, sub = fc0 >> 4;
  const uint8_t *a1 = f + 4, *a2 = f + 10, *a3 = f + 16;
  uint32_t now = millis();
  frames++;

  portENTER_CRITICAL(&mux);
  if (ftype == 0) {  // ------------------------------------------- management
    if (sub == 8 || sub == 5) {  // beacon / probe response
      if (len < 36) goto done;
      Bss *b = bssGet(a3, true);
      bool fresh = b->lastSeen == 0 || now - b->lastSeen > 5000;
      b->lastSeen = now;
      b->rssi = rssi;
      b->channel = ch;
      const uint8_t *ssid;
      int sl;
      if (sub == 8 && !fresh) {  // only re-parse a beacon every 5 s
        goto done;
      }
      b->beaconInterval = f[32] | (f[33] << 8);
      parseIes(f + 36, len - 36, b, &ssid, &sl);
      if (sub == 8) {
        b->hidden = !ssidReal(ssid, sl);
        if (!b->hidden) {
          memcpy(b->ssid, ssid, min(sl, 32));
          b->ssid[min(sl, 32)] = 0;
        }
      } else if (ssidReal(ssid, sl)) {  // probe response: real name, maybe of a hidden network
        char name[33];
        memcpy(name, ssid, min(sl, 32));
        name[min(sl, 32)] = 0;
        if (b->hidden || !b->ssid[0]) strlcpy(b->revealed, name, sizeof b->revealed);
        int k = b - bsss;
        uint32_t h = hashStr(ssid, sl);
        bool seen = false;
        for (int i = 0; i < 8; i++) seen |= respHash[k][i] == h;
        if (!seen && b->probeRespNames < 8) respHash[k][b->probeRespNames++] = h;
      }
    } else if (sub == 4) {  // probe request
      const uint8_t *ssid;
      int sl;
      parseIes(f + 24, len - 24, nullptr, &ssid, &sl);
      Prober *p = proberGet(a2);
      p->lastSeen = now;
      p->rssi = rssi;
      p->count++;
      if (!ssidReal(ssid, sl)) p->wildcard = true;
      else {
        char name[33];
        memcpy(name, ssid, min(sl, 32));
        name[min(sl, 32)] = 0;
        bool have = false;
        for (int i = 0; i < p->nSsids; i++) have |= strcmp(p->ssids[i], name) == 0;
        if (!have) {
          if (p->nSsids < PROBE_SSIDS) strlcpy(p->ssids[p->nSsids++], name, 33);
          else {
            memmove(p->ssids[0], p->ssids[1], 33 * (PROBE_SSIDS - 1));
            strlcpy(p->ssids[PROBE_SSIDS - 1], name, 33);
          }
        }
      }
    } else if (sub == 0 || sub == 2) {  // (re)association request: reveals hidden names
      int off = sub == 0 ? 28 : 34;
      if (len > off) {
        const uint8_t *ssid;
        int sl;
        parseIes(f + off, len - off, nullptr, &ssid, &sl);
        Bss *b = bssGet(a3, false);
        if (b && ssidReal(ssid, sl) && (b->hidden || !b->ssid[0])) {
          memcpy(b->revealed, ssid, min(sl, 32));
          b->revealed[min(sl, 32)] = 0;
        }
      }
      Client *c = clientGet(a2);
      memcpy(c->bssid, a3, 6);
      c->rssi = rssi, c->channel = ch, c->lastSeen = now, c->frames++;
    } else if ((sub == 12 || sub == 10) && !(fc1 & 0x40)) {
      // Deauth / disassoc. Protected ones (PMF) can't be forged, so only
      // unprotected frames count towards an attack.
      deauthWin++;
      if (isGroup(a1)) deauthBcastWin++;
      memcpy(deauthSrc, a2, 6);
      memcpy(deauthDst, a1, 6);
      if (len >= 26) deauthReason = f[24] | (f[25] << 8);
      deauthMinute[(now / 10000) % 6]++;
    }
  } else if (ftype == 2) {  // ------------------------------------- data
    bool toDs = fc1 & 1, fromDs = fc1 & 2;
    const uint8_t *sta = nullptr, *ap = nullptr;
    bool fromSta = false;
    if (toDs && !fromDs) sta = a2, ap = a1, fromSta = true;
    else if (fromDs && !toDs) sta = a1, ap = a2;
    if (sta && !isGroup(sta) && !isAp(sta)) {
      Client *c = clientGet(sta);
      memcpy(c->bssid, ap, 6);
      c->channel = ch;
      c->lastSeen = now;
      c->frames++;
      c->bytes += len;
      if (fromSta) c->rssi = rssi;
    }
  }
done:
  portEXIT_CRITICAL(&mux);
}

// ------------------------------------------------------------------ control
static void applyPromisc() {
  bool want = enabled;
  if (want == promisc) return;
  if (want) {
    wifi_promiscuous_filter_t flt = {.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA};
    esp_wifi_set_promiscuous_filter(&flt);
    esp_wifi_set_promiscuous_rx_cb(onFrame);
    esp_wifi_set_promiscuous(true);
  } else {
    esp_wifi_set_promiscuous(false);
  }
  promisc = want;
}

void begin() {
  clients = (Client *)heap_caps_calloc(MAX_CLIENTS, sizeof(Client), MALLOC_CAP_SPIRAM);
  probers = (Prober *)heap_caps_calloc(MAX_PROBERS, sizeof(Prober), MALLOC_CAP_SPIRAM);
  bsss = (Bss *)heap_caps_calloc(MAX_BSS, sizeof(Bss), MALLOC_CAP_SPIRAM);
  respHash = (uint32_t(*)[8])heap_caps_calloc(MAX_BSS, sizeof(uint32_t) * 8, MALLOC_CAP_SPIRAM);
  enabled = clients && probers && bsss && respHash;
  applyPromisc();
}

void setEnabled(bool on) {
  if (!clients) return;
  enabled = on || hop;
  applyPromisc();
}

void setHop(bool on) {
  if (on == hop) return;
  hop = on;
  if (on) {
    WiFi.setAutoReconnect(false);
    WiFi.disconnect();
    enabled = true;
    applyPromisc();
    hopIdx = 0;
    hopStarted = hopAt = millis();
    esp_wifi_set_channel(HOP_CH[0], WIFI_SECOND_CHAN_NONE);
    Serial.println("# air: hopping all channels (Wi-Fi disconnected)");
  } else {
    WiFi.setAutoReconnect(true);
    Serial.println("# air: hop finished");
  }
}
bool hopping() { return hop; }
int hopChannel() { return hop ? HOP_CH[hopIdx] : 0; }
uint32_t hopLeftMs() { return hop ? HOP_FOR_MS - min(HOP_FOR_MS, millis() - hopStarted) : 0; }

// Security level for evil-twin comparisons: 0 open, 1 WEP, 2 WPA, 3 WPA2, 4 WPA3.
static int levelOfAuth(wifi_auth_mode_t a) {
  switch (a) {
    case WIFI_AUTH_OPEN:
    case WIFI_AUTH_OWE: return 0;
    case WIFI_AUTH_WEP: return 1;
    case WIFI_AUTH_WPA_PSK: return 2;
    case WIFI_AUTH_WPA3_PSK:
    case WIFI_AUTH_WPA3_ENTERPRISE: return 4;
    default: return 3;
  }
}

static void checkEvilTwins() {
  if (WiFi.status() != WL_CONNECTED) return;
  wifi_ap_record_t me = {};
  if (esp_wifi_sta_get_ap_info(&me) != ESP_OK) return;
  int mine = levelOfAuth(me.authmode);
  static uint8_t flagged[16][6];
  static int nFlagged = 0;
  for (int i = 0; i < WifiScan::count(); i++) {
    const auto &a = WifiScan::ap(i);
    if (strcmp(a.ssid, (const char *)me.ssid) != 0) continue;
    int theirs = levelOfAuth((wifi_auth_mode_t)a.auth);
    if (theirs >= mine) continue;
    bool done = false;
    for (int k = 0; k < nFlagged; k++) done |= macEq(flagged[k], a.bssid);
    if (done) continue;
    if (nFlagged < 16) memcpy(flagged[nFlagged++], a.bssid, 6);
    lastAlertOfKind[1] = 0;
    addAlert(DANGER, 1, 0, "Evil twin? \"%s\" with weaker security on %02X:%02X:%02X:%02X:%02X:%02X ch %d",
             a.ssid, a.bssid[0], a.bssid[1], a.bssid[2], a.bssid[3], a.bssid[4], a.bssid[5], a.ch);
  }
  // Karma: one access point answering probe requests for many different names.
  for (int i = 0; i < nBss; i++) {
    if (bsss[i].probeRespNames >= 4) {
      const uint8_t *b = bsss[i].bssid;
      addAlert(DANGER, 2, 600000, "Karma? %02X:%02X:%02X:%02X:%02X:%02X answers for %d network names", b[0], b[1],
               b[2], b[3], b[4], b[5], bsss[i].probeRespNames);
    }
  }
}

void poll() {
  uint32_t now = millis();
  if (hop) {
    uint8_t ch = HOP_CH[hopIdx];
    if (now - hopAt >= (ch <= 14 ? 220u : 150u)) {
      hopAt = now;
      hopIdx = (hopIdx + 1) % sizeof HOP_CH;
      esp_wifi_set_channel(HOP_CH[hopIdx], WIFI_SECOND_CHAN_NONE);
    }
    if (now - hopStarted > HOP_FOR_MS) setHop(false);
  }

  static uint32_t lastWin = 0, lastSort = 0, lastTwin = 0;
  if (now - lastWin >= 5000) {  // 5-second windows
    lastWin = now;
    portENTER_CRITICAL(&mux);
    uint16_t d = deauthWin, db = deauthBcastWin, nb = newBssWin;
    uint8_t src[6], dst[6];
    memcpy(src, deauthSrc, 6);
    memcpy(dst, deauthDst, 6);
    uint16_t reason = deauthReason;
    deauthWin = deauthBcastWin = newBssWin = 0;
    deauthMinute[((now / 10000) + 1) % 6] = 0;  // clear the bucket we'll use next
    portEXIT_CRITICAL(&mux);
    // Access points disconnect devices on purpose (band steering, roaming
    // assist, idle timeouts), a few at a time. An attack sends dozens a second,
    // or "disconnect everyone" broadcasts.
    bool fromOwn = false;
    for (int i = 0; i < WifiScan::count(); i++)
      if (WifiScan::ap(i).own && macEq(WifiScan::ap(i).bssid, src)) fromOwn = true;
    char to[24];
    if (isGroup(dst)) strcpy(to, "everyone");
    else snprintf(to, sizeof to, "%02X:%02X:%02X:%02X:%02X:%02X", dst[0], dst[1], dst[2], dst[3], dst[4], dst[5]);
    if (db >= 3 || d >= 40) {
      addAlert(DANGER, 0, 30000, "Deauth flood: %u in 5 s from %02X:%02X:%02X:%02X:%02X:%02X to %s (reason %u)", d,
               src[0], src[1], src[2], src[3], src[4], src[5], to, reason);
    } else if (d >= 8) {
      addAlert(fromOwn ? INFO : WARN, 4, 120000, "%s %02X:%02X:%02X:%02X:%02X:%02X disconnected devices %u times in 5 s (reason %u)",
               fromOwn ? "Your access point" : "Access point", src[0], src[1], src[2], src[3], src[4], src[5], d, reason);
    }
    if (nb > 25 && now > 60000) addAlert(WARN, 3, 120000, "Beacon flood? %u new access points in 5 s", nb);
  }
  if (now - lastTwin >= 5000) {
    lastTwin = now;
    checkEvilTwins();
  }
  if (now - lastSort >= 1000 && clients) {  // most recent first, for the screen
    lastSort = now;
    portENTER_CRITICAL(&mux);
    std::sort(clients, clients + nClients, [](const Client &a, const Client &b) { return a.lastSeen > b.lastSeen; });
    std::sort(probers, probers + nProbers, [](const Prober &a, const Prober &b) { return a.lastSeen > b.lastSeen; });
    portEXIT_CRITICAL(&mux);
  }
}

int clientCount() { return nClients; }
const Client &client(int i) { return clients[i]; }
int proberCount() { return nProbers; }
const Prober &prober(int i) { return probers[i]; }
int bssCount() { return nBss; }
const Bss &bss(int i) { return bsss[i]; }
const Bss *bssFor(const uint8_t *bssid) {
  for (int i = 0; i < nBss; i++)
    if (macEq(bsss[i].bssid, bssid)) return &bsss[i];
  return nullptr;
}
int clientsOf(const uint8_t *bssid) {
  int n = 0;
  uint32_t now = millis();
  for (int i = 0; i < nClients; i++)
    if (macEq(clients[i].bssid, bssid) && now - clients[i].lastSeen < 600000) n++;
  return n;
}
const char *revealedSsid(const uint8_t *bssid) {
  const Bss *b = bssFor(bssid);
  return b ? b->revealed : "";
}
void raise(Severity sev, const char *fmt, ...) {
  char text[72];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(text, sizeof text, fmt, ap);
  va_end(ap);
  lastAlertOfKind[5] = 0;
  addAlert(sev, 5, 0, "%s", text);
}

int alertCount() { return nAlerts; }
const Alert &alert(int i) { return alerts[i]; }
uint32_t alertSerial() { return alertSer; }
uint32_t framesSeen() { return frames; }
uint32_t deauthsLastMinute() {
  uint32_t s = 0;
  for (uint32_t v : deauthMinute) s += v;
  return s;
}

const char *akmText(uint16_t akm, char *out, size_t n) {
  out[0] = 0;
  struct { uint16_t bit; const char *name; } names[] = {
      {AKM_SAE, "SAE"},          {AKM_SAE_EXT, "SAE-EXT"},   {AKM_FT_SAE, "FT-SAE"},
      {AKM_PSK, "PSK"},          {AKM_PSK_SHA256, "PSK-256"}, {AKM_FT_PSK, "FT-PSK"},
      {AKM_8021X, "802.1X"},     {AKM_8021X_SHA256, "802.1X-256"}, {AKM_FT_8021X, "FT-802.1X"},
      {AKM_SUITEB, "Suite-B"},   {AKM_OWE, "OWE"},           {AKM_OTHER, "other"},
  };
  for (auto &x : names)
    if (akm & x.bit) snprintf(out + strlen(out), n - strlen(out), "%s%s", out[0] ? " " : "", x.name);
  if (!out[0]) strlcpy(out, "none", n);
  return out;
}

const char *cipherText(uint8_t c, char *out, size_t n) {
  out[0] = 0;
  const char *names[] = {"TKIP", "CCMP", "GCMP", "GCMP-256", "CCMP-256"};
  for (int i = 0; i < 5; i++)
    if (c & (1 << i)) snprintf(out + strlen(out), n - strlen(out), "%s%s", out[0] ? " " : "", names[i]);
  if (!out[0]) strlcpy(out, "-", n);
  return out;
}

}  // namespace AirMonitor
