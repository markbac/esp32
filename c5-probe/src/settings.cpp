/**
 * @file settings.cpp
 * @brief NVS-backed settings (Preferences namespace "settings").
 */
#include "settings.h"

#include <Preferences.h>

#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif

namespace Settings {

static Preferences prefs;
static Config cfg;

void begin() {
  prefs.begin("settings", false);
  // First boot: the network from secrets.h.
  if (!prefs.isKey("ssid")) {
    prefs.putString("ssid", WIFI_SSID);
    prefs.putString("pass", WIFI_PASSWORD);
  }
  prefs.getString("ssid", cfg.ssid, sizeof cfg.ssid);
  prefs.getString("pass", cfg.password, sizeof cfg.password);
  cfg.mode = (Mode)prefs.getUChar("mode", (uint8_t)Mode::Both);
  if ((uint8_t)cfg.mode > (uint8_t)Mode::Zigbee) cfg.mode = Mode::Both;
  cfg.bluetooth = prefs.getBool("ble", true);
  cfg.brightness = constrain(prefs.getUChar("bright", 80), 10, 100);
  cfg.dimAfterS = prefs.getUShort("dim", 0);  // power saving isn't a concern: stay on
  cfg.rotation = (Rotation)prefs.getChar("rot", (int8_t)Rotation::Auto);
}

const Config &get() { return cfg; }

void setWifi(const char *ssid, const char *password) {
  strlcpy(cfg.ssid, ssid, sizeof cfg.ssid);
  strlcpy(cfg.password, password, sizeof cfg.password);
  prefs.putString("ssid", cfg.ssid);
  prefs.putString("pass", cfg.password);
}
void setMode(Mode m) {
  cfg.mode = m;
  prefs.putUChar("mode", (uint8_t)m);
}
void setBluetooth(bool on) {
  cfg.bluetooth = on;
  prefs.putBool("ble", on);
}
void setBrightness(uint8_t p) {
  cfg.brightness = constrain(p, 10, 100);
  prefs.putUChar("bright", cfg.brightness);
}
void setDimAfter(uint16_t s) {
  cfg.dimAfterS = s;
  prefs.putUShort("dim", s);
}
void setRotation(Rotation r) {
  cfg.rotation = r;
  prefs.putChar("rot", (int8_t)r);
}

const char *modeName(Mode m) {
  switch (m) {
    case Mode::WiFi: return "Wi-Fi";
    case Mode::Zigbee: return "Zigbee";
    default: return "Both";
  }
}

}  // namespace Settings
