#include "probe.h"

#include <ArduinoJson.h>
#include <EspFleet.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_wifi.h>
#include <time.h>

#include "air_monitor.h"
#include "ble_scan.h"
#include "board.h"
#include "radio.h"
#include "settings.h"
#include "wifi_scan.h"
#include "zigbee_scan.h"

namespace Probe {

Env env;

// The request being answered. The EspFleet library has the web server, and asks from loop().
static const FleetRequest *request;
static String *reply;
static int replyCode;
static WiFiUDP udp;
static Preferences prefs;
static char probeId[16];
static char token[33] = "";
static char roomName[40] = "", spotName[40] = "";
static char code[7] = "";
static uint32_t codeAt = 0;
static int codeTries = 0;
static uint32_t requests = 0;
static bool mdnsUp = false;
static uint32_t lastBeacon = 0;
static constexpr uint32_t CODE_MS = 300000;

const char *id() { return probeId; }
bool adopted() { return token[0] != 0; }
const char *pairingCode() { return code; }
uint32_t pairingLeftMs() { return code[0] ? CODE_MS - (millis() - codeAt) : 0; }
const char *room() { return roomName; }
const char *spot() { return spotName; }
uint32_t apiRequests() { return requests; }

void forget() {
  token[0] = 0;
  roomName[0] = spotName[0] = 0;
  prefs.remove("token");
  prefs.remove("room");
  prefs.remove("spot");
  if (mdnsUp) MDNS.addServiceTxt("hndprobe", "tcp", "adopted", "0");
}

static void isoTime(char *out, size_t n) {
  time_t t = time(nullptr);
  if (t < 1700000000) {
    strlcpy(out, "", n);
    return;
  }
  struct tm tm;
  gmtime_r(&t, &tm);
  strftime(out, n, "%Y-%m-%dT%H:%M:%SZ", &tm);
}

static void macStr(const uint8_t *b, char *out) {
  sprintf(out, "%02x:%02x:%02x:%02x:%02x:%02x", b[0], b[1], b[2], b[3], b[4], b[5]);
}

static void stamp(JsonDocument &doc) {
  char t[24];
  isoTime(t, sizeof t);
  doc["probe"] = probeId;
  doc["time"] = t;
  if (roomName[0]) doc["placement"]["room"] = roomName;
  if (spotName[0]) doc["placement"]["spot"] = spotName;
}

static void send(int status, JsonDocument &doc) {
  serializeJson(doc, *reply);
  replyCode = status;
}

static void error(int status, const char *msg) {
  JsonDocument doc;
  doc["error"] = msg;
  send(status, doc);
}

static bool authorised() {
  requests++;
  if (!adopted()) return true;
  if (!strncmp(request->auth, "Bearer ", 7) && !strcmp(request->auth + 7, token)) return true;
  error(401, "token required");
  return false;
}

// JSON body. An empty one is the same as {}.
static bool body(JsonDocument &doc) {
  if (!*request->body) return true;
  return !strncmp(request->type, "application/json", 16) && !deserializeJson(doc, request->body);
}

// A value from the ?query, which never needs decoding here.
static String query(const char *name) {
  const char *p = strchr(request->path, '?');
  size_t n = strlen(name);
  while (p) {
    p++;
    if (!strncmp(p, name, n) && p[n] == '=') return String(p + n + 1).substring(0, strcspn(p + n + 1, "&"));
    p = strchr(p, '&');
  }
  return "";
}

// ------------------------------------------------------------------ handlers
static void handleInfo() {
  requests++;
  JsonDocument doc;
  stamp(doc);
  doc["chip"] = "ESP32-C5";
  doc["board"] = "Waveshare ESP32-C5-Touch-LCD-2.8";
  doc["firmware"] = FIRMWARE;
  JsonArray bands = doc["bands"].to<JsonArray>();
  bands.add("2.4");
  bands.add("5");
  doc["uptime_s"] = millis() / 1000;
  doc["adopted"] = adopted();
  doc["pairing"] = code[0] != 0;
  doc["mode"] = Settings::modeName(Settings::get().mode);
  doc["bluetooth"] = Settings::get().bluetooth;
  JsonObject w = doc["wifi"].to<JsonObject>();
  bool up = WiFi.status() == WL_CONNECTED;
  w["connected"] = up;
  if (up) {
    char b[18];
    macStr(WiFi.BSSID(), b);
    w["ssid"] = WiFi.SSID();
    w["bssid"] = b;
    wifi_ap_record_t ap = {};
    int ch = esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.primary : WiFi.channel();
    w["channel"] = ch;
    w["band"] = ch > 14 ? "5" : "2.4";
    w["rssi"] = WiFi.RSSI();
    w["ip"] = WiFi.localIP().toString();
  }
  JsonArray caps = doc["capabilities"].to<JsonArray>();
  for (const char *c : {"wifi_scan", "air_monitor", "alerts", "ble_scan", "zigbee_scan", "zigbee_sniff", "env", "screen"})
    caps.add(c);
  if (!isnan(env.battV)) doc["battery_v"] = serialized(String(env.battV, 2));
  send(200, doc);
}

static void handleAdopt() {
  requests++;
  snprintf(code, sizeof code, "%06lu", (unsigned long)(esp_random() % 1000000));
  codeAt = millis();
  codeTries = 0;
  JsonDocument doc;
  stamp(doc);
  doc["code_shown"] = true;
  doc["expires_s"] = CODE_MS / 1000;
  send(200, doc);
}

static void handleAdoptConfirm() {
  requests++;
  JsonDocument in;
  if (!body(in)) return error(400, "bad JSON");
  if (!code[0]) return error(409, "no pairing in progress");
  if (++codeTries > 3) {
    code[0] = 0;
    return error(403, "too many attempts; start again");
  }
  if (strcmp(in["code"] | "", code) != 0) return error(403, "wrong code");
  for (int i = 0; i < 32; i++) token[i] = "0123456789abcdef"[esp_random() & 15];
  token[32] = 0;
  prefs.putString("token", token);
  code[0] = 0;
  if (mdnsUp) MDNS.addServiceTxt("hndprobe", "tcp", "adopted", "1");
  JsonDocument doc;
  stamp(doc);
  doc["token"] = token;
  send(200, doc);
}

static void handlePlacement() {
  if (!authorised()) return;
  JsonDocument in;
  if (!body(in)) return error(400, "bad JSON");
  strlcpy(roomName, in["room"] | "", sizeof roomName);
  strlcpy(spotName, in["spot"] | "", sizeof spotName);
  prefs.putString("room", roomName);
  prefs.putString("spot", spotName);
  JsonDocument doc;
  stamp(doc);
  send(200, doc);
}

static void handleWifi() {
  if (!authorised()) return;
  String band = query("band");
  JsonDocument doc;
  stamp(doc);
  doc["band"] = band.length() ? band : "all";
  doc["scans"] = WifiScan::scanCount();
  doc["age_s"] = WifiScan::lastScanMs() ? (millis() - WifiScan::lastScanMs()) / 1000 : -1;
  JsonArray arr = doc["aps"].to<JsonArray>();
  for (int i = 0; i < WifiScan::count(); i++) {
    const auto &a = WifiScan::ap(i);
    bool is5 = a.ch > 14;
    if (band == "2.4" && is5) continue;
    if (band == "5" && !is5) continue;
    JsonObject o = arr.add<JsonObject>();
    char b[18];
    macStr(a.bssid, b);
    o["ssid"] = a.ssid;
    o["bssid"] = b;
    o["channel"] = a.ch;
    o["band"] = is5 ? "5" : "2.4";
    o["rssi"] = a.rssi;
    o["auth"] = a.auth;
    o["wifi6"] = a.wifi6;
    o["pairwise_cipher"] = a.pairwise;
    o["group_cipher"] = a.group;
    JsonArray phy = o["phy"].to<JsonArray>();
    const char *phyNames[] = {"b", "g", "n", "a", "ac", "ax", "lr"};
    for (int k = 0; k < 7; k++)
      if (a.phy & (1 << k)) phy.add(phyNames[k]);
    o["width_mhz"] = a.width;
    o["wps"] = a.wps;
    if (a.country[0]) o["country"] = a.country;
    if (!a.ssid[0]) {
      o["hidden"] = true;
      const char *rv = AirMonitor::revealedSsid(a.bssid);
      if (rv[0]) o["revealed_ssid"] = rv;
    }
    if (const AirMonitor::Bss *bs = AirMonitor::bssFor(a.bssid)) {  // from its beacons
      char t[64];
      o["akm"] = AirMonitor::akmText(bs->akm, t, sizeof t);
      o["pmf"] = bs->pmfRequired ? "required" : bs->pmfCapable ? "capable" : "off";
      o["beacon_interval_tu"] = bs->beaconInterval;
    }
    o["clients"] = AirMonitor::clientsOf(a.bssid);
    o["own"] = a.own;
    o["joined"] = a.joined;
    o["seen_s_ago"] = (millis() - a.lastSeen) / 1000;
    JsonArray h = o["history"].to<JsonArray>();
    for (int k = 0; k < a.histN; k++) {
      if (a.hist[k] == -128) h.add(nullptr);
      else h.add(a.hist[k]);
    }
  }
  send(200, doc);
}

static void handleZigbee() {
  if (!authorised()) return;
  using namespace ZigbeeScan;
  JsonDocument doc;
  stamp(doc);
  doc["band"] = "802.15.4";
  doc["running"] = running();
  doc["scans"] = scanCount();
  doc["age_s"] = lastScanMs() ? (millis() - lastScanMs()) / 1000 : -1;
  if (lastError()[0]) doc["error"] = lastError();
  uint16_t wifi = WifiScan::own24Channels();
  JsonArray wch = doc["own_wifi_24_channels"].to<JsonArray>();
  for (int w = 1; w <= 14; w++)
    if (wifi & (1 << w)) wch.add(w);
  if (scanCount()) doc["recommended_channel"] = recommend(wifi);
  JsonArray chs = doc["channels"].to<JsonArray>();
  for (int ch = FIRST_CH; ch <= LAST_CH && scanCount(); ch++) {
    const Channel &c = channel(ch);
    JsonObject o = chs.add<JsonObject>();
    o["channel"] = ch;
    o["energy_avg"] = c.energyAvg;
    o["energy_max"] = c.energyMax;
    o["frames"] = c.frames;
    o["overlaps_own_wifi"] = overlapsWifi(ch, wifi);
  }
  JsonArray ps = doc["pans"].to<JsonArray>();
  for (int i = 0; i < panCount(); i++) {
    const Pan &p = pan(i);
    JsonObject o = ps.add<JsonObject>();
    char hex[8];
    snprintf(hex, sizeof hex, "0x%04X", p.panId);
    o["pan_id"] = hex;
    o["channel"] = p.channel;
    o["kind"] = p.kind == ZIGBEE ? "zigbee" : p.kind == THREAD ? "thread" : "unknown";
    o["rssi"] = p.rssi;
    o["lqi"] = p.lqi;
    o["frames"] = p.frames;
    o["beacon"] = p.beacon;
    if (p.beacon) {
      o["beacons"] = p.beacons;
      o["permit_join"] = p.permitJoin;
      o["coordinator_seen"] = p.coordinator;
      char ext[24];
      snprintf(ext, sizeof ext, "%02X%02X%02X%02X%02X%02X%02X%02X", p.extPan[0], p.extPan[1], p.extPan[2],
               p.extPan[3], p.extPan[4], p.extPan[5], p.extPan[6], p.extPan[7]);
      if (p.kind != UNKNOWN) o["ext_pan_id"] = ext;
      if (p.kind == ZIGBEE) {
        o["stack_profile"] = p.stackProfile;
        o["router_capacity"] = p.routerCapacity;
      }
      if (p.kind == THREAD) o["name"] = p.name;
    }
  }
  send(200, doc);
}

static void handleZigbeeStart() {
  if (!authorised()) return;
  if (!Radio::zigbeeAllowed()) return error(409, "802.15.4 is off in Wi-Fi mode");
  bool already = ZigbeeScan::running();
  ZigbeeScan::start();
  JsonDocument doc;
  stamp(doc);
  doc["started"] = !already;
  doc["running"] = true;
  send(202, doc);
}

static void handleEnv() {
  if (!authorised()) return;
  JsonDocument doc;
  stamp(doc);
  if (!isnan(env.tempC)) doc["temp_c"] = serialized(String(env.tempC, 1));
  if (!isnan(env.rh)) doc["rh"] = serialized(String(env.rh, 1));
  if (!isnan(env.battV)) doc["battery_v"] = serialized(String(env.battV, 2));
  doc["moving"] = env.moving;
  JsonArray a = doc["accel_g"].to<JsonArray>();
  a.add(serialized(String(env.ax, 2)));
  a.add(serialized(String(env.ay, 2)));
  a.add(serialized(String(env.az, 2)));
  send(200, doc);
}

static void macOut(JsonObject o, const char *key, const uint8_t *m) {
  char b[18];
  macStr(m, b);
  o[key] = b;
}

static void handleAir() {
  if (!authorised()) return;
  using namespace AirMonitor;
  JsonDocument doc;
  stamp(doc);
  doc["frames"] = framesSeen();
  doc["hopping"] = hopping();
  doc["deauths_last_minute"] = deauthsLastMinute();
  uint32_t now = millis();
  JsonArray cs = doc["clients"].to<JsonArray>();
  for (int i = 0; i < clientCount(); i++) {
    const AirMonitor::Client &c = client(i);
    JsonObject o = cs.add<JsonObject>();
    macOut(o, "mac", c.mac);
    if (c.bssid[0] | c.bssid[1] | c.bssid[2] | c.bssid[3] | c.bssid[4] | c.bssid[5]) macOut(o, "bssid", c.bssid);
    o["random_mac"] = c.randomMac;
    o["rssi"] = c.rssi;
    o["channel"] = c.channel;
    o["frames"] = c.frames;
    o["bytes"] = c.bytes;
    o["seen_s_ago"] = (now - c.lastSeen) / 1000;
  }
  JsonArray ps = doc["probes"].to<JsonArray>();
  for (int i = 0; i < proberCount(); i++) {
    const Prober &p = prober(i);
    JsonObject o = ps.add<JsonObject>();
    macOut(o, "mac", p.mac);
    o["random_mac"] = p.randomMac;
    o["rssi"] = p.rssi;
    o["count"] = p.count;
    o["wildcard"] = p.wildcard;
    JsonArray ss = o["ssids"].to<JsonArray>();
    for (int k = 0; k < p.nSsids; k++) ss.add(p.ssids[k]);
    o["seen_s_ago"] = (now - p.lastSeen) / 1000;
  }
  JsonArray bs = doc["access_points"].to<JsonArray>();
  for (int i = 0; i < bssCount(); i++) {
    const Bss &b = bss(i);
    JsonObject o = bs.add<JsonObject>();
    char t[64];
    macOut(o, "bssid", b.bssid);
    o["ssid"] = b.ssid;
    o["hidden"] = b.hidden;
    if (b.revealed[0]) o["revealed_ssid"] = b.revealed;
    o["channel"] = b.channel;
    o["rssi"] = b.rssi;
    o["security"] = b.rsn ? (b.wpa1 ? "WPA/WPA2" : "RSN") : b.wpa1 ? "WPA" : "none/WEP";
    o["akm"] = akmText(b.akm, t, sizeof t);
    o["pairwise"] = cipherText(b.pairwise, t, sizeof t);
    o["group"] = cipherText(b.group, t, sizeof t);
    o["pmf"] = b.pmfRequired ? "required" : b.pmfCapable ? "capable" : "off";
    o["wps"] = b.wps;
    o["clients"] = clientsOf(b.bssid);
  }
  send(200, doc);
}

static void handleAlerts() {
  if (!authorised()) return;
  JsonDocument doc;
  stamp(doc);
  JsonArray as = doc["alerts"].to<JsonArray>();
  uint32_t now = millis();
  for (int i = 0; i < AirMonitor::alertCount(); i++) {
    const auto &a = AirMonitor::alert(i);
    JsonObject o = as.add<JsonObject>();
    o["severity"] = a.sev == AirMonitor::DANGER ? "danger" : a.sev == AirMonitor::WARN ? "warn" : "info";
    o["text"] = a.text;
    o["s_ago"] = (now - a.at) / 1000;
  }
  send(200, doc);
}

static void handleBle() {
  if (!authorised()) return;
  JsonDocument doc;
  stamp(doc);
  uint32_t now = millis();
  JsonArray ds = doc["devices"].to<JsonArray>();
  for (int i = 0; i < BleScan::count(); i++) {
    const auto &d = BleScan::dev(i);
    JsonObject o = ds.add<JsonObject>();
    char b[18];
    snprintf(b, sizeof b, "%02x:%02x:%02x:%02x:%02x:%02x", d.addr[0], d.addr[1], d.addr[2], d.addr[3], d.addr[4], d.addr[5]);
    o["address"] = b;
    o["address_type"] = d.addrType ? (d.randomStatic ? "random-static" : "random") : "public";
    if (d.name[0]) o["name"] = d.name;
    if (d.kind) o["kind"] = BleScan::kindName(d.kind);
    o["tracker"] = BleScan::isTracker(d.kind);
    if (d.company != 0xFFFF) {
      o["company_id"] = d.company;
      if (const char *cn = BleScan::companyName(d.company)) o["company"] = cn;
    }
    if (d.nUuids) {
      JsonArray u = o["services"].to<JsonArray>();
      for (int k = 0; k < d.nUuids; k++) {
        char h[8];
        snprintf(h, sizeof h, "%04X", d.uuids[k]);
        u.add(h);
      }
    }
    if (d.txPower != -128) o["tx_power"] = d.txPower;
    if (d.appearance) o["appearance"] = d.appearance;
    o["connectable"] = d.connectable;
    o["rssi"] = d.rssi;
    o["count"] = d.count;
    o["first_seen_s_ago"] = (now - d.firstSeen) / 1000;
    o["seen_s_ago"] = (now - d.lastSeen) / 1000;
  }
  send(200, doc);
}

static void handleZbNodes() {
  if (!authorised()) return;
  using namespace ZigbeeScan;
  JsonDocument doc;
  stamp(doc);
  doc["sniffing"] = sniffing();
  doc["channel"] = sniffChannel();
  doc["frames"] = sniffFrames();
  doc["frames_per_s"] = serialized(String(sniffRate(), 1));
  uint32_t now = millis();
  JsonArray ns = doc["devices"].to<JsonArray>();
  for (int i = 0; i < nodeCount(); i++) {
    const Node &nd = node(i);
    JsonObject o = ns.add<JsonObject>();
    char a[24], pan[8];
    if (nd.ext)
      snprintf(a, sizeof a, "%02X%02X%02X%02X%02X%02X%02X%02X", nd.addr[0], nd.addr[1], nd.addr[2], nd.addr[3],
               nd.addr[4], nd.addr[5], nd.addr[6], nd.addr[7]);
    else snprintf(a, sizeof a, "0x%02X%02X", nd.addr[0], nd.addr[1]);
    snprintf(pan, sizeof pan, "0x%04X", nd.pan);
    o["address"] = a;
    o["pan_id"] = pan;
    o["frames"] = nd.frames;
    o["data"] = nd.data;
    o["commands"] = nd.cmds;
    o["beacons"] = nd.beacons;
    o["secured"] = nd.secured;
    o["rssi"] = nd.rssi;
    o["lqi"] = nd.lqi;
    o["seen_s_ago"] = (now - nd.lastSeen) / 1000;
  }
  send(200, doc);
}

static void handleZbSniff() {
  if (!authorised()) return;
  if (!Radio::zigbeeAllowed()) return error(409, "802.15.4 is off in Wi-Fi mode");
  JsonDocument in;
  if (!body(in)) return error(400, "bad JSON");
  int ch = in["channel"] | 0;
  if (in["stop"] | false) ZigbeeScan::sniffStop();
  else if (ch < 11 || ch > 26) return error(400, "channel 11..26 required");
  else ZigbeeScan::sniffStart(ch, in["seconds"] | 60);
  JsonDocument doc;
  stamp(doc);
  doc["sniffing"] = ZigbeeScan::sniffing();
  doc["channel"] = ZigbeeScan::sniffChannel();
  send(202, doc);
}

struct Route {
  bool get;
  const char *path;
  void (*handle)();
  const char *does;
};
static const Route ROUTES[] = {
    {true, "/api/info", handleInfo, "What the probe is, and its Wi-Fi link"},
    {false, "/api/adopt", handleAdopt, "MeshLens: show a code on the screen"},
    {false, "/api/adopt/confirm", handleAdoptConfirm, "MeshLens: swap the code for a token"},
    {false, "/api/placement", handlePlacement, "Say which room it is in"},
    {true, "/api/wifi.json", handleWifi, "Wi-Fi networks heard"},
    {true, "/api/zigbee.json", handleZigbee, "Zigbee and Thread channels"},
    {false, "/api/zigbee", handleZigbeeStart, "Scan the Zigbee channels"},
    {true, "/api/env", handleEnv, "Temperature, humidity and movement"},
    {true, "/api/air.json", handleAir, "Devices heard on Wi-Fi"},
    {true, "/api/alerts.json", handleAlerts, "Alerts"},
    {true, "/api/ble.json", handleBle, "Bluetooth devices heard"},
    {true, "/api/zigbee/devices.json", handleZbNodes, "Zigbee devices heard"},
    {false, "/api/zigbee/sniff", handleZbSniff, "Listen on one Zigbee channel"},
};

// ------------------------------------------------------------------ discovery
static void beacon() {
  if (WiFi.status() != WL_CONNECTED) return;
  JsonDocument doc;
  doc["type"] = "hndprobe";
  doc["id"] = probeId;
  doc["chip"] = "ESP32-C5";
  JsonArray bands = doc["bands"].to<JsonArray>();
  bands.add("2.4");
  bands.add("5");
  doc["fw"] = FIRMWARE;
  doc["adopted"] = adopted();
  doc["ip"] = WiFi.localIP().toString();
  doc["port"] = 80;
  char buf[256];
  size_t n = serializeJson(doc, buf, sizeof buf);
  IPAddress bcast = WiFi.localIP() | ~WiFi.subnetMask();
  udp.beginPacket(bcast, BEACON_PORT);
  udp.write((const uint8_t *)buf, n);
  udp.endPacket();
}

static void startMdns() {
  if (!MDNS.begin(WiFi.getHostname())) return;
  MDNS.addService("hndprobe", "tcp", 80);
  MDNS.addServiceTxt("hndprobe", "tcp", "id", (const char *)probeId);
  MDNS.addServiceTxt("hndprobe", "tcp", "chip", "ESP32-C5");
  MDNS.addServiceTxt("hndprobe", "tcp", "bands", "2.4,5");
  MDNS.addServiceTxt("hndprobe", "tcp", "fw", FIRMWARE);
  MDNS.addServiceTxt("hndprobe", "tcp", "adopted", adopted() ? "1" : "0");
  MDNS.addService("http", "tcp", 80);
  mdnsUp = true;
  Serial.printf("# mdns: %s.local, _hndprobe._tcp\n", WiFi.getHostname());
}

void begin() {
  uint8_t mac[6];
  WiFi.macAddress(mac);
  snprintf(probeId, sizeof probeId, "c5-%02x%02x%02x", mac[3], mac[4], mac[5]);
  prefs.begin("probe", false);
  prefs.getString("token", token, sizeof token);
  prefs.getString("room", roomName, sizeof roomName);
  prefs.getString("spot", spotName, sizeof spotName);

  fleet_paths([](JsonObject paths) {
    for (const Route &t : ROUTES) {
      JsonObject o = paths[t.path][t.get ? "get" : "post"].to<JsonObject>();
      o["summary"] = t.does;
      o["responses"]["200"]["description"] = "JSON";
    }
  });
}

int answer(const FleetRequest &r, String &out, const char *&) {
  size_t n = strcspn(r.path, "?");
  bool known = false;
  for (const Route &t : ROUTES) {
    if (strlen(t.path) != n || strncmp(t.path, r.path, n)) continue;
    known = true;
    if (strcmp(r.method, t.get ? "GET" : "POST")) continue;
    request = &r;
    reply = &out;
    replyCode = 500;
    t.handle();
    return replyCode;
  }
  if (!known) return 404;
  out = "{\"error\":\"method not allowed\"}";
  return 405;
}

void poll() {
  bool up = WiFi.status() == WL_CONNECTED;
  if (up && !mdnsUp) startMdns();
  if (code[0] && millis() - codeAt > CODE_MS) code[0] = 0;
  if (up && (lastBeacon == 0 || millis() - lastBeacon > 30000)) {
    lastBeacon = millis();
    beacon();
  }
}

}  // namespace Probe
