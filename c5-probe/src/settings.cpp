/**
 * @file settings.cpp
 * @brief NVS-backed settings (Preferences namespace "settings").
 */
#include "settings.h"

#include <EspFleet.h>
#include <Preferences.h>

#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif

namespace Settings {

static Preferences prefs;  // the Wi-Fi network. Everything else is kept by the EspFleet library, which also shows it on ESP Fleet's page.
static Config cfg;

static int brightness = 80, dim = 0;  // power saving isn't a concern: stay on
static bool bluetooth = true;
static String mode = "both", rotation = "auto";
static const char *const MODES[] = {"both", "wifi", "zigbee"};
static const char *const ROTATIONS[] = {"auto", "0", "1", "2", "3"};  // Rotation::Auto is -1

static void take() {
  cfg.brightness = brightness;
  cfg.dimAfterS = dim;
  cfg.bluetooth = bluetooth;
  for (int i = 0; i < 3; i++)
    if (mode == MODES[i]) cfg.mode = (Mode)i;
  for (int i = 0; i < 5; i++)
    if (rotation == ROTATIONS[i]) cfg.rotation = (Rotation)(i - 1);
}

static void keep(const char *key) {
  take();
  fleet_store(key);
}

void begin() {
  prefs.begin("settings", false);
  // First boot: the network from secrets.h.
  if (!prefs.isKey("ssid")) {
    prefs.putString("ssid", WIFI_SSID);
    prefs.putString("pass", WIFI_PASSWORD);
  }
  prefs.getString("ssid", cfg.ssid, sizeof cfg.ssid);
  prefs.getString("pass", cfg.password, sizeof cfg.password);

  fleet_int({.key = "bright", .title = "Brightness", .unit = "%", .group = "Screen", .changed = take}, &brightness, 10, 100);
  fleet_int({.key = "dim", .title = "Dim after", .unit = "s", .group = "Screen", .help = "Without a touch. 0 is never.", .changed = take}, &dim, 0, 3600, 30);
  fleet_choice({.key = "rotation", .title = "Which way up", .group = "Screen", .changed = take}, &rotation,
               {{"auto", "As it stands"}, {"0", "Upright"}, {"1", "Landscape"}, {"2", "Upright, other way"}, {"3", "Landscape, other way"}});
  fleet_choice({.key = "mode", .title = "Radio for", .group = "Radio", .help = "Wi-Fi and Zigbee share one aerial.", .changed = take}, &mode,
               {{"both", "Both"}, {"wifi", "Wi-Fi only"}, {"zigbee", "Zigbee first"}});
  fleet_bool({.key = "ble", .title = "Look for Bluetooth devices", .group = "Radio", .changed = take}, &bluetooth);

  // Firmware before 0.3.0 kept these itself. Take them over, once.
  if (!prefs.getBool("moved", false)) {
    brightness = constrain(prefs.getUChar("bright", 80), 10, 100);
    dim = min<int>(prefs.getUShort("dim", 0) / 30 * 30, 3600);
    bluetooth = prefs.getBool("ble", true);
    mode = MODES[min<int>(prefs.getUChar("mode", 0), 3) % 3];
    rotation = ROTATIONS[constrain(prefs.getChar("rot", -1), -1, 3) + 1];
    for (const char *key : {"bright", "dim", "ble", "mode", "rotation"}) fleet_store(key);
    prefs.putBool("moved", true);
  }
  take();
}

const Config &get() { return cfg; }

void setWifi(const char *ssid, const char *password) {
  strlcpy(cfg.ssid, ssid, sizeof cfg.ssid);
  strlcpy(cfg.password, password, sizeof cfg.password);
  prefs.putString("ssid", cfg.ssid);
  prefs.putString("pass", cfg.password);
}
void setMode(Mode m) {
  mode = MODES[(int)m];
  keep("mode");
}
void setBluetooth(bool on) {
  bluetooth = on;
  keep("ble");
}
void setBrightness(uint8_t p) {
  brightness = constrain(p, 10, 100);
  keep("bright");
}
void setDimAfter(uint16_t s) {
  dim = s;
  keep("dim");
}
void setRotation(Rotation r) {
  rotation = ROTATIONS[(int)r + 1];
  keep("rotation");
}

const char *modeName(Mode m) {
  switch (m) {
    case Mode::WiFi: return "Wi-Fi";
    case Mode::Zigbee: return "Zigbee";
    default: return "Both";
  }
}

}  // namespace Settings
