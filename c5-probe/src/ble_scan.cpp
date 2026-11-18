#include "ble_scan.h"

#include <BLEDevice.h>
#include <algorithm>
#include <esp_heap_caps.h>

#include "air_monitor.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"

namespace BleScan {

static Dev *devs = nullptr;
static int n = 0;
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static bool ready = false, continuous = false, paused = false, active = false, activeMode = false, enabled = true;
static uint32_t nextBackground = 15000, scanEnds = 0;

static uint8_t followAddr[6];
static bool following = false;
static int8_t hist[HIST];
static int histN = 0;
static int8_t secondBest = -128;
static uint32_t secondAt = 0;

bool isTracker(Kind k) { return k == K_FINDMY || k == K_SMARTTAG || k == K_TILE || k == K_GOOGLE_FMDN || k == K_CHIPOLO; }

const char *kindName(Kind k) {
  static const char *names[] = {"",           "Apple device", "AirPods / Beats", "Apple Find My", "Samsung SmartTag",
                                "Tile",       "Google Find My", "Chipolo",       "Windows device", "Samsung device",
                                "Google device", "Fast Pair accessory", "iBeacon", "Eddystone beacon"};
  return k < K_KIND_COUNT ? names[k] : "";
}

const char *companyName(uint16_t id) {
  switch (id) {
    case 0x004C: return "Apple";
    case 0x0006: return "Microsoft";
    case 0x0075: return "Samsung";
    case 0x00E0: return "Google";
    case 0x0087: return "Garmin";
    case 0x0157: return "Huami";
    case 0x0171: return "Amazon";
    case 0x01DA: return "Logitech";
    case 0x02E5: return "Espressif";
    case 0x0059: return "Nordic";
    case 0x0499: return "Ruuvi";
    case 0x038F: return "Xiaomi";
    case 0x0310: return "SGL Italia";
    case 0x000D: return "TI";
    case 0x0131: return "Cypress";
    case 0x0822: return "Adafruit";
    default: return nullptr;
  }
}

// ------------------------------------------------------------------ advertisement parsing
static void classify(Dev &d, const uint8_t *p, int len) {
  int i = 0;
  while (i + 1 < len) {
    int l = p[i];
    if (l == 0 || i + 1 + l > len) break;
    uint8_t t = p[i + 1];
    const uint8_t *v = p + i + 2;
    int vl = l - 1;
    switch (t) {
      case 0x08:
      case 0x09: {  // name
        int m = min(vl, (int)sizeof d.name - 1);
        if (t == 0x09 || !d.name[0]) {
          memcpy(d.name, v, m);
          d.name[m] = 0;
        }
        break;
      }
      case 0x0A:
        if (vl >= 1) d.txPower = (int8_t)v[0];
        break;
      case 0x19:
        if (vl >= 2) d.appearance = v[0] | (v[1] << 8);
        break;
      case 0x02:
      case 0x03:  // 16-bit service UUIDs
        for (int k = 0; k + 1 < vl && d.nUuids < 4; k += 2) {
          uint16_t u = v[k] | (v[k + 1] << 8);
          bool have = false;
          for (int j = 0; j < d.nUuids; j++) have |= d.uuids[j] == u;
          if (!have) d.uuids[d.nUuids++] = u;
          if (u == 0xFEED || u == 0xFEEC) d.kind = K_TILE;
          if (u == 0xFE33) d.kind = K_CHIPOLO;
        }
        break;
      case 0x16:  // service data, 16-bit UUID
        if (vl >= 2) {
          uint16_t u = v[0] | (v[1] << 8);
          bool have = false;
          for (int j = 0; j < d.nUuids; j++) have |= d.uuids[j] == u;
          if (!have && d.nUuids < 4) d.uuids[d.nUuids++] = u;
          if (u == 0xFD5A) d.kind = K_SMARTTAG;
          else if (u == 0xFEED || u == 0xFEEC) d.kind = K_TILE;
          else if (u == 0xFE33) d.kind = K_CHIPOLO;
          else if (u == 0xFE2C && d.kind == K_OTHER) d.kind = K_FASTPAIR;
          else if (u == 0xFEAA && vl >= 3) d.kind = (v[2] == 0x40 || v[2] == 0x41) ? K_GOOGLE_FMDN : K_EDDYSTONE;
        }
        break;
      case 0xFF:  // manufacturer data
        if (vl >= 2) {
          d.company = v[0] | (v[1] << 8);
          if (d.company == 0x004C && vl >= 3) {
            uint8_t at = v[2];
            if (at == 0x12) d.kind = K_FINDMY;
            else if (at == 0x07) d.kind = K_AIRPODS;
            else if (at == 0x02 && vl >= 4 && v[3] == 0x15) d.kind = K_IBEACON;
            else if (d.kind == K_OTHER) d.kind = K_APPLE;
          } else if (d.company == 0x0006 && d.kind == K_OTHER) d.kind = K_MICROSOFT;
          else if (d.company == 0x0075 && d.kind == K_OTHER) d.kind = K_SAMSUNG;
          else if (d.company == 0x00E0 && d.kind == K_OTHER) d.kind = K_GOOGLE;
        }
        break;
    }
    i += 1 + l;
  }
}

static int onGap(struct ble_gap_event *ev, void *) {
  if (ev->type == BLE_GAP_EVENT_DISC_COMPLETE) {
    active = false;
    return 0;
  }
  if (ev->type != BLE_GAP_EVENT_DISC) return 0;
  const auto &dsc = ev->disc;
  uint8_t addr[6];
  for (int i = 0; i < 6; i++) addr[i] = dsc.addr.val[5 - i];
  uint32_t now = millis();

  portENTER_CRITICAL(&mux);
  int k = -1;
  for (int i = 0; i < n; i++)
    if (memcmp(devs[i].addr, addr, 6) == 0) {
      k = i;
      break;
    }
  if (k < 0) {
    if (n < MAX_DEVS) k = n++;
    else {  // replace the one heard longest ago
      k = 0;
      for (int i = 1; i < n; i++)
        if (devs[i].lastSeen < devs[k].lastSeen) k = i;
    }
    Dev &d = devs[k];
    memset(&d, 0, sizeof d);
    memcpy(d.addr, addr, 6);
    d.addrType = dsc.addr.type & 1;
    d.randomStatic = d.addrType && (addr[0] & 0xC0) == 0xC0;
    d.company = 0xFFFF;
    d.txPower = -128;
    d.rssiAvg = dsc.rssi;
    d.firstSeen = now;
  }
  Dev &d = devs[k];
  d.rssi = dsc.rssi;
  d.rssiAvg = (d.rssiAvg * 3 + dsc.rssi) / 4;
  d.lastSeen = now;
  d.count++;
  if (dsc.event_type == BLE_HCI_ADV_RPT_EVTYPE_ADV_IND || dsc.event_type == BLE_HCI_ADV_RPT_EVTYPE_DIR_IND)
    d.connectable = true;
  classify(d, dsc.data, dsc.length_data);
  if (following && memcmp(addr, followAddr, 6) == 0 && dsc.rssi > secondBest) secondBest = dsc.rssi;
  portEXIT_CRITICAL(&mux);
  return 0;
}

// ------------------------------------------------------------------ control
static void startScan(uint32_t ms, bool activeScan) {
  if (!ready) return;
  if (ble_gap_disc_active()) ble_gap_disc_cancel();
  struct ble_gap_disc_params p = {};
  p.itvl = 0x60;                       // 60 ms
  p.window = following ? 0x58 : 0x30;  // half duty normally (air time for Wi-Fi); nearly all while finding
  p.filter_duplicates = 0;
  p.passive = activeScan ? 0 : 1;
  int rc = ble_gap_disc(BLE_OWN_ADDR_PUBLIC, ms ? (int32_t)ms : BLE_HS_FOREVER, &p, onGap, nullptr);
  active = rc == 0 || rc == BLE_HS_EALREADY;
  activeMode = activeScan;
  scanEnds = ms ? millis() + ms : 0;
  if (rc && rc != BLE_HS_EALREADY) Serial.printf("# ble: scan start failed rc=%d\n", rc);
}

static void stopScan() {
  if (ready && ble_gap_disc_active()) ble_gap_disc_cancel();
  active = false;
}

void begin() {
  devs = (Dev *)heap_caps_calloc(MAX_DEVS, sizeof(Dev), MALLOC_CAP_SPIRAM);
  if (!devs) return;
  ready = BLEDevice::init("");
  Serial.printf("# ble: %s\n", ready ? "ready" : "init FAILED");
}

static void trackerAlerts() {
  // A tracker that has been around for 20+ minutes, heard many times.
  static uint8_t warned[8][6];
  static int nWarned = 0;
  uint32_t now = millis();
  for (int i = 0; i < n; i++) {
    const Dev &d = devs[i];
    if (!isTracker(d.kind) || now - d.lastSeen > 120000 || d.lastSeen - d.firstSeen < 1200000 || d.count < 20) continue;
    bool done = false;
    for (int k = 0; k < nWarned; k++) done |= memcmp(warned[k], d.addr, 6) == 0;
    if (done) continue;
    if (nWarned < 8) memcpy(warned[nWarned++], d.addr, 6);
    AirMonitor::raise(AirMonitor::WARN, "%s %02X:%02X:%02X:%02X:%02X:%02X has been near for %lu min", kindName(d.kind),
                      d.addr[0], d.addr[1], d.addr[2], d.addr[3], d.addr[4], d.addr[5],
                      (unsigned long)((d.lastSeen - d.firstSeen) / 60000));
  }
}

void poll() {
  if (!ready) return;
  uint32_t now = millis();
  if (paused || !enabled) {
    if (active) stopScan();
  } else if (continuous) {
    // Restart every 30 s so a host reset or a missed completion can't leave us idle.
    if (!active || !ble_gap_disc_active() || !activeMode || now > scanEnds) startScan(30000, true);
  } else {
    if (active && activeMode) stopScan();  // tab closed: drop back to background
    if (!active && (int32_t)(now - nextBackground) >= 0) {
      startScan(6000, false);
      nextBackground = now + 60000;
    }
  }
  if (following && now - secondAt >= 1000) {  // one sample per second for the find view
    secondAt = now;
    portENTER_CRITICAL(&mux);
    if (histN == HIST) memmove(hist, hist + 1, HIST - 1);
    else histN++;
    hist[histN - 1] = secondBest;
    secondBest = -128;
    portEXIT_CRITICAL(&mux);
  }
  static uint32_t lastSort = 0, lastAlert = 0;
  if (now - lastSort >= 1000) {
    lastSort = now;
    portENTER_CRITICAL(&mux);
    std::sort(devs, devs + n, [now](const Dev &a, const Dev &b) {
      bool ra = now - a.lastSeen < 30000, rb = now - b.lastSeen < 30000;
      if (ra != rb) return ra;
      return a.rssiAvg > b.rssiAvg;
    });
    portEXIT_CRITICAL(&mux);
  }
  if (now - lastAlert >= 30000) {
    lastAlert = now;
    trackerAlerts();
  }
}

void setMode(bool c) { continuous = c; }
void setEnabled(bool on) { enabled = on; }
bool enabledNow() { return enabled; }
void setPaused(bool p) { paused = p; }
bool scanning() { return active; }
int count() { return n; }
const Dev &dev(int i) { return devs[i]; }
const Dev *find(const uint8_t *addr) {
  for (int i = 0; i < n; i++)
    if (memcmp(devs[i].addr, addr, 6) == 0) return &devs[i];
  return nullptr;
}

void follow(const uint8_t *addr) {
  portENTER_CRITICAL(&mux);
  bool was = following;
  following = addr != nullptr;
  if (addr) memcpy(followAddr, addr, 6);
  histN = 0;
  secondBest = -128;
  portEXIT_CRITICAL(&mux);
  if (was != following && continuous && !paused) startScan(30000, true);  // apply the new duty cycle
}
const int8_t *followHistory(int &count) {
  count = histN;
  return hist;
}

}  // namespace BleScan
