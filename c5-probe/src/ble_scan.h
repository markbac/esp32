/**
 * @file ble_scan.h
 * @brief Bluetooth LE scanner and tracker finder (NimBLE).
 *
 * Background: a 6 s passive scan every minute, so trackers that stay with
 * you are noticed. On the BT tab: continuous active scanning (names from
 * scan responses). The find view samples one device's signal every second.
 *
 * Recognises Apple Find My (AirTag / lost Apple devices), Samsung SmartTag,
 * Tile, Google Find My Device, Chipolo, plus Apple / Microsoft / Samsung /
 * Google devices, iBeacon / Eddystone beacons and Fast Pair accessories.
 * Android phones also advertise Google Find My, so not every tracker is a tag.
 */
#pragma once
#include <Arduino.h>

namespace BleScan {

static constexpr int MAX_DEVS = 128;  ///< devices kept (oldest replaced)
static constexpr int HIST = 60;       ///< seconds of signal history in the find view

/** What a device is, from its advertisement. */
enum Kind : uint8_t {
  K_OTHER, K_APPLE, K_AIRPODS, K_FINDMY, K_SMARTTAG, K_TILE, K_GOOGLE_FMDN, K_CHIPOLO,
  K_MICROSOFT, K_SAMSUNG, K_GOOGLE, K_FASTPAIR, K_IBEACON, K_EDDYSTONE, K_KIND_COUNT
};

/** One advertiser (by address). */
struct Dev {
  uint8_t addr[6];          // most significant byte first, as usually written
  uint8_t addrType;         // 0 public, 1 random
  bool randomStatic, connectable;
  int8_t rssi, rssiAvg;
  int8_t txPower;           // -128 = not advertised
  char name[24];
  uint16_t company;         // 0xFFFF = none
  uint16_t appearance;
  uint16_t uuids[4];        // 16-bit service UUIDs (list or service data)
  uint8_t nUuids;
  Kind kind;
  uint32_t firstSeen, lastSeen, count;
};

void begin();                    ///< start NimBLE (host memory in PSRAM)
void poll();                     ///< call from loop(): scan scheduling, sorting, tracker alerts
void setMode(bool continuous);   ///< BT tab open: continuous active scanning
void setPaused(bool paused);     ///< speed test / Zigbee scan
void setEnabled(bool on);        ///< Bluetooth setting: off = no scanning at all
bool enabledNow();
bool scanning();

int count();
const Dev &dev(int i);           ///< heard in the last 30 s first, then strongest
const Dev *find(const uint8_t *addr);
bool isTracker(Kind k);
const char *kindName(Kind k);
const char *companyName(uint16_t id);  ///< nullptr if not in the small table

/** Find view: sample one device's signal every second (nullptr = stop). Scans harder meanwhile. */
void follow(const uint8_t *addr);
const int8_t *followHistory(int &n);   ///< newest last; -128 = not heard that second

}  // namespace BleScan
