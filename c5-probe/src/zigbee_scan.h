/**
 * @file zigbee_scan.h
 * @brief IEEE 802.15.4 (Zigbee / Thread) channel scanner and live sniffer.
 *
 * **Scan**: for each channel 11..26, measure the energy, send one standard
 * beacon request (as any Zigbee device does when looking for a network) and
 * listen for beacons and traffic. Beacons name the networks: Zigbee PAN ID,
 * extended PAN ID and "permit join"; Thread network name. About 5 s.
 *
 * **Sniff**: listen on one channel and list the devices talking (MAC source
 * addresses, PAN, coordinator / router, MAC-secured = Thread).
 *
 * Only frame headers and beacon payloads are read.
 *
 * @warning The C5 shares one radio between Wi-Fi and 802.15.4. Calling
 * esp_ieee802154_disable() while Wi-Fi runs leaves Wi-Fi deaf until a power
 * cycle (Arduino 3.3 / IDF 5.5). So begin() enables 802.15.4 once and it is
 * only ever put to sleep. Enabling it also heals a board left in that state.
 */
#pragma once
#include <Arduino.h>

namespace ZigbeeScan {

static constexpr int FIRST_CH = 11, LAST_CH = 26, NCH = 16;  ///< 2.4 GHz O-QPSK channels
static constexpr int MAX_PANS = 16;                           ///< networks kept per scan

/** Per-channel results of the last scan. */
struct Channel {
  int8_t energyMax;   // dBm, strongest of the samples
  int8_t energyAvg;   // dBm
  uint16_t frames;    // frames heard while listening
  int8_t bestRssi;    // strongest frame, -128 = none
};

/** Network type, from the beacon payload (or MAC security for Thread traffic). */
enum Kind : uint8_t { UNKNOWN, ZIGBEE, THREAD };

/** One network (PAN) heard during the scan. */
struct Pan {
  uint16_t panId;
  uint8_t channel;
  Kind kind;
  int8_t rssi;            // strongest beacon / frame
  uint8_t lqi;
  bool beacon;            // seen a beacon (otherwise only traffic)
  bool coordinator;       // beacon came from the PAN coordinator
  bool permitJoin;        // accepting new devices right now
  bool routerCapacity;    // Zigbee: a router can join
  uint8_t stackProfile;   // Zigbee: 2 = Zigbee PRO
  uint8_t extPan[8];      // Zigbee / Thread extended PAN ID (from beacon)
  char name[17];          // Thread network name
  uint16_t frames;
  uint8_t beacons;        // beacons from this PAN (≈ routers that answered)
};

void begin();                 ///< right after Wi-Fi starts: enables 802.15.4, then sleeps it
void start();                 ///< start a channel scan (non-blocking; stops a sniff)
bool running();               ///< a channel scan is in progress
int progressChannel();        ///< channel being scanned, 0 = idle
uint32_t lastScanMs();        ///< millis() at the end of the last scan, 0 = never
uint32_t scanCount();
const char *lastError();      ///< "" if none

const Channel &channel(int ch);  ///< ch 11..26
int panCount();
const Pan &pan(int i);           ///< beacons first, then strongest

static constexpr int MAX_NODES = 64;  ///< devices kept by the sniffer
/** One device heard by the sniffer (by MAC source address). */
struct Node {
  uint16_t pan;
  uint8_t addr[8];        // short address in addr[0..1] (shown as 0xABCD), or extended (MSB first)
  bool ext;
  bool secured;           // sends MAC-secured frames (Thread)
  bool beacons;           // sends beacons: coordinator / router
  uint32_t frames, data, cmds;
  int8_t rssi;
  uint8_t lqi;
  uint32_t firstSeen, lastSeen;
};
/** Zigbee mode: 802.15.4 gets radio priority and the sniffer listens without breaks.
 *  Otherwise Wi-Fi has priority and the sniffer listens 400 ms in every 550 ms. */
void setFocus(bool on);
bool focused();
/** Listen on channel ch for seconds (0 = until stopped). Queued if a scan is running;
 *  retunes if already sniffing. Clears the device list when it starts. */
void sniffStart(int ch, uint32_t seconds = 0);
void sniffStop();
bool sniffing();
int sniffChannel();
uint32_t sniffFrames();
float sniffRate();               ///< frames per second, over the last 2 s
int nodeCount();
const Node &node(int i);         ///< in the order first heard

/** Does 802.15.4 channel ch overlap any Wi-Fi channel in wifiMask (bit n = channel n)? */
bool overlapsWifi(int ch, uint16_t wifiMask);
/** Quietest channel clear of wifiMask and of other networks; 15 / 20 / 25 slightly preferred. */
int recommend(uint16_t wifiMask);

}  // namespace ZigbeeScan
