/**
 * @file radio.h
 * @brief Who gets the radio, and when.
 *
 * The ESP32-C5 has one RF front end shared by Wi-Fi (station + promiscuous
 * monitor + scans), Bluetooth LE and IEEE 802.15.4. This module turns the
 * radio mode (Settings) plus what the visible page needs (a Demand) into
 * on/off decisions for each scanner, in one place, every loop.
 *
 * | Mode   | Wi-Fi monitor | Background Wi-Fi scans | 802.15.4 | Bluetooth |
 * |--------|---------------|------------------------|----------|-----------|
 * | Both   | on            | every 3 min            | on demand, sniffer in bursts | if enabled |
 * | Wi-Fi  | on            | every 3 min            | never    | if enabled |
 * | Zigbee | off           | off                    | priority, sniffer continuous | if enabled |
 *
 * Speed tests always get the radio to themselves.
 */
#pragma once
#include <Arduino.h>

namespace Radio {

/** What the visible page needs from the radio. Pages fill this in. */
struct Demand {
  bool speedTest = false;      ///< a speed test is (or may be) running: nothing else
  bool channelsPage = false;   ///< shared CHANNELS page runs its own Wi-Fi scan
  bool networksPage = false;   ///< NETWORKS page wants fresh scans (every 20 s)
  bool bluetoothPage = false;  ///< BT page: continuous active scanning
};

/** Apply the mode and demand. Call every loop, before the scanners' poll(). */
void update(const Demand &d);

/** True when 802.15.4 may be used in the current mode. */
bool zigbeeAllowed();

/** True when the Wi-Fi monitor (devices, probes, attack alerts) runs in this mode. */
bool monitorAllowed();

}  // namespace Radio
