/**
 * @file settings.h
 * @brief User settings, kept in NVS (flash) so they survive a reboot.
 *
 * Everything the SETUP tab can change lives here: the Wi-Fi network the probe
 * joins, the radio mode, Bluetooth on/off, and screen preferences. On first
 * boot the Wi-Fi network comes from include/secrets.h; after that, whatever
 * was chosen on the screen (or sent with the serial `net` command) wins.
 */
#pragma once
#include <Arduino.h>

namespace Settings {

/** Which radios the probe uses. They share one antenna and one RF front end. */
enum class Mode : uint8_t {
  Both,    ///< Wi-Fi and 802.15.4 share the radio (default)
  WiFi,    ///< Wi-Fi only: 802.15.4 never scans or listens; ZIGBEE tab hidden
  Zigbee,  ///< 802.15.4 first: continuous sniffing, Wi-Fi monitor off (Wi-Fi stays joined for the API)
};

/** Rotation preference. Auto follows the motion sensor. */
enum class Rotation : int8_t { Auto = -1, Portrait = 0, Landscape = 1, PortraitFlipped = 2, LandscapeFlipped = 3 };

/** The saved settings. Read with get(); change with the setters, which save. */
struct Config {
  char ssid[33];           ///< Wi-Fi network to join
  char password[65];       ///< its password ("" for an open network)
  Mode mode;               ///< radio mode
  bool bluetooth;          ///< Bluetooth LE scanning on/off
  uint8_t brightness;      ///< backlight, 10..100 %
  uint16_t dimAfterS;      ///< dim the screen after this many idle seconds; 0 = never
  Rotation rotation;       ///< screen orientation
};

/** Load from NVS (falls back to secrets.h and defaults). Call once at boot, after fleet_check_crash(). */
void begin();

/** The current settings. */
const Config &get();

/** Save a new Wi-Fi network. Does not reconnect; see Net::join(). */
void setWifi(const char *ssid, const char *password);
void setMode(Mode m);
void setBluetooth(bool on);
void setBrightness(uint8_t percent);
void setDimAfter(uint16_t seconds);
void setRotation(Rotation r);

/** Human-readable name of a mode ("Both", "Wi-Fi", "Zigbee"). */
const char *modeName(Mode m);

}  // namespace Settings
