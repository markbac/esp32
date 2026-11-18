/**
 * @file radio.cpp
 * @brief Radio-sharing policy (see radio.h for the table).
 */
#include "radio.h"

#include "air_monitor.h"
#include "ble_scan.h"
#include "settings.h"
#include "wifi_scan.h"
#include "zigbee_scan.h"

namespace Radio {

using Settings::Mode;

bool zigbeeAllowed() { return Settings::get().mode != Mode::WiFi; }
bool monitorAllowed() { return Settings::get().mode != Mode::Zigbee; }

void update(const Demand &d) {
  const auto &cfg = Settings::get();
  bool zigbeeMode = cfg.mode == Mode::Zigbee;

  // 802.15.4: in Wi-Fi mode stop anything running; in Zigbee mode it gets priority.
  if (!zigbeeAllowed()) {
    if (ZigbeeScan::sniffing()) ZigbeeScan::sniffStop();
  }
  ZigbeeScan::setFocus(zigbeeMode);

  // Wi-Fi monitor (promiscuous): off for speed tests and in Zigbee mode.
  AirMonitor::setEnabled(monitorAllowed() && !d.speedTest);

  // Wi-Fi scans: never during speed tests, Zigbee scans, hopping, the shared
  // CHANNELS page (it scans itself) or Zigbee mode.
  WifiScan::setPaused(d.speedTest || d.channelsPage || ZigbeeScan::running() || AirMonitor::hopping() || zigbeeMode);
  WifiScan::setFast(d.networksPage);

  // Bluetooth: off if disabled; paused for tests and Zigbee scans.
  BleScan::setEnabled(cfg.bluetooth);
  BleScan::setPaused(d.speedTest || ZigbeeScan::running() || (zigbeeMode && ZigbeeScan::sniffing()));
  BleScan::setMode(d.bluetoothPage);
}

}  // namespace Radio
