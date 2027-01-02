/**
 * @file    main.cpp
 * @brief   CrowPanel 7" as a picture panel: LumaBoard draws the pages, this shows them.
 *
 * @details On the panel itself: touch, backlight and sleep, the Wi-Fi tests, SD
 *          logs, and a clock for when the server is away. ESP Fleet does its
 *          settings and updates.
 */
#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <EspFleet.h>
#include <WebServer.h>
#include <WiFi.h>

#include "air_survey.h"
#include "board_config.h"
#include "config.h"
#include "connectivity.h"
#include "display.h"
#include "log.h"
#include "net_test.h"
#include "remote.h"
#include "secrets_include.h"
#include "settings.h"
#include "ui_draw.h"
#include "wifi_scan.h"

#ifndef PANEL_SERVER
#define PANEL_SERVER "http://your-server:8107"
#endif

/// Raise it for every build that goes to ESP Fleet.
#define PANEL_VERSION "1.0.2"

using namespace UiDraw;

namespace {

constexpr int TOOLS_PORT = 8080;
WebServer tools(TOOLS_PORT);  ///< Logs and Wi-Fi tests. Port 80 is ESP Fleet's, see answer().
String serverUrl = PANEL_SERVER;
char joinCode[12] = "";  ///< Shown until somebody types it into ESP Fleet.
bool netMode = false;    ///< Showing the panel's own Network pages.
bool wasOnline = false;
bool asleep = false;
bool redraw = true;
int backlight = -1;
ScreenRules rules;  ///< From the server; until then, what was saved last time.
uint32_t wakeUntilMs = 0, lastTouch = 0, lastRender = 0, lastSlow = 0, lastFlush = 0;
uint32_t drawMs = 0;
uint32_t sizeKB = 0, slotKB = 0;  ///< Read once: reading flash holds up the screen.
float refreshHz = 0;  ///< Measured over the last second or so.
bool wasDown = false, swallow = false;
int startX = 0, startY = 0, lastX = 0, lastY = 0;

const char *const TABS[] = {"Signal", "Crowding", "Test", "Monitor", "Help", "Back"};
constexpr int TAB_COUNT = 6, BTN_NETWORK = 900;

/** @brief Copy the finished page to the screen in strips: all at once, it would starve the screen's refresh. */
void showCanvas() {
  constexpr int STRIP = 8;
  auto &lcd = Display::lcd();
  for (int y = 0; y < H; y += STRIP) {
    lcd.setClipRect(0, y, W, STRIP);
    canvas.pushSprite(&lcd, 0, 0);
    delayMicroseconds(300);
  }
  lcd.clearClipRect();
}

bool due(uint32_t &last, uint32_t ms) {
  if (millis() - last < ms) return false;
  last = millis();
  return true;
}

void clockText(char *buf, size_t n) {
  tm t;
  if (Net::localTime(t)) snprintf(buf, n, "%02d:%02d", t.tm_hour, t.tm_min);
  else strlcpy(buf, "--:--", n);
}

void drawNetwork() {
  clearButtons(state.page);
  canvas.fillScreen(C::BG);
  switch (state.page) {
    case Page::NetCrowd: pageNetCrowd(); break;
    case Page::NetTest: pageNetTest(); break;
    case Page::NetMonitor: pageNetMonitor(); break;
    case Page::NetHelp: pageNetHelp(); break;
    default: pageWifi();
  }
  canvas.fillRect(0, 0, W, TOP_H, C::BAR);
  char now[8];
  clockText(now, sizeof(now));
  text(now, 12, TOP_H / 2, F::M, C::TEXT, td::middle_left);
  text("Network", W / 2, TOP_H / 2, F::M, C::TEXT, td::middle_center);
  wifiBars(W - 36, 13, Net::bars(), Net::connected());
  canvas.fillRect(0, TAB_Y, W, TAB_H, C::BAR);
  for (int i = 0; i < TAB_COUNT; ++i) {
    const bool on = static_cast<int>(state.page) == static_cast<int>(Page::Wifi) + i;
    const int x = i * W / TAB_COUNT, w = W / TAB_COUNT;
    if (on && i < TAB_COUNT - 1) canvas.fillRect(x, TAB_Y, w, TAB_H, C::CARD2);
    text(TABS[i], x + w / 2, TAB_Y + TAB_H / 2, F::S, on || i == TAB_COUNT - 1 ? C::ACCENT : C::MUTED, td::middle_center);
  }
}

void drawOffline() {
  clearButtons(state.page);
  canvas.fillScreen(C::BG);
  char now[8];
  clockText(now, sizeof(now));
  text(now, W / 2, 150, F::HUGE, C::TEXT, td::middle_center);
  text(Net::connected() ? "Can't reach LumaBoard" : "No Wi-Fi", W / 2, 260, F::M, C::MUTED, td::middle_center);
  text("Trying again by itself", W / 2, 296, F::S, C::DIM, td::middle_center);
  button(BTN_NETWORK, W / 2 - 120, 350, 240, 56, "Network tools");
}

/** @brief A strip over the top of any page. The code mustn't be sent anywhere, so it is drawn here. */
void drawJoinCode() {
  canvas.fillRect(0, 0, W, 48, C::ACCENT);
  text((String("To add this panel, type ") + joinCode + " in ESP Fleet").c_str(), W / 2, 24, F::M, C::BG, td::middle_center);
}

void drawPicture(const uint8_t *jpg, size_t len) {
  if (!canvas.drawJpg(jpg, len, 0, 0)) Log::println("[panel] picture couldn't be drawn");
}

void render() {
  const uint32_t t0 = millis();
  if (netMode) drawNetwork();
  else if (!Remote::online()) drawOffline();
  else if (!Remote::picture(redraw, drawPicture)) return;  // Nothing new.
  if (*joinCode) drawJoinCode();
  showCanvas();
  drawMs = millis() - t0;
  redraw = false;
}

void openNetwork(bool open) {
  netMode = open;
  Remote::setActive(!open);  // The air survey needs the radio to itself.
  redraw = true;
}

void tap(int x, int y) {
  redraw = true;
  if (!netMode) {
    if (!Remote::online()) {
      if (buttonAt(x, y) == BTN_NETWORK) openNetwork(true);
      return;
    }
    redraw = false;
    // Shown at once, before the server answers; the next picture covers it.
    if (Remote::tap(x, y)) Display::lcd().drawCircle(x, y, 22, C::ACCENT);
    return;
  }
  if (y >= TAB_Y) {
    const int i = constrain(x * TAB_COUNT / W, 0, TAB_COUNT - 1);
    if (i == TAB_COUNT - 1) openNetwork(false);
    else state.page = static_cast<Page>(static_cast<int>(Page::Wifi) + i);
    return;
  }
  switch (state.page) {
    case Page::Wifi: tapWifi(x, y); break;
    case Page::NetCrowd: tapNetCrowd(x, y); break;
    case Page::NetTest: tapNetTest(x, y); break;
    case Page::NetMonitor: tapNetMonitor(x, y); break;
    default: break;
  }
}

void touch() {
  int x = 0, y = 0;
  const bool down = Display::touch(x, y);
  if (down && (asleep || static_cast<int32_t>(wakeUntilMs - millis()) > 0)) wakeUntilMs = millis() + CP_WAKE_MS;
  if (asleep && down) swallow = true;  // The touch that wakes the screen doesn't press anything.
  if (swallow) {
    swallow = down;
    wasDown = false;
    return;
  }
  if (down) {
    if (!wasDown) startX = x, startY = y;
    lastX = x, lastY = y;
  } else if (wasDown) {
    const int dx = lastX - startX, dy = lastY - startY;
    if (abs(dx) < CP_TAP_MAX_MOVE_PX && abs(dy) < CP_TAP_MAX_MOVE_PX) {
      tap(startX, startY);
    } else if (netMode && abs(dy) > CP_DRAG_MIN_PX) {
      if (state.page == Page::Wifi) dragWifi(dy);
      if (state.page == Page::NetMonitor) dragNetMonitor(dy);
      redraw = true;
    }
  }
  wasDown = down;
}

/** @brief The rules kept in flash. The dimming times aren't: they change daily and come with the first picture. */
void loadRules() {
  const SettingsData cfg = Settings::get();
  rules.day = max<int>(cfg.backlightDay, 5);
  rules.night = cfg.backlightNight;
  rules.sleep = cfg.sleepEnabled;
  rules.sleepFrom = cfg.sleepStartMin;
  rules.sleepTo = cfg.sleepEndMin;
}

void saveRules() {
  SettingsData cfg = Settings::get();
  if (cfg.backlightDay == rules.day && cfg.backlightNight == rules.night && cfg.sleepEnabled == (rules.sleep != 0) &&
      cfg.sleepStartMin == rules.sleepFrom && cfg.sleepEndMin == rules.sleepTo) return;
  cfg.backlightDay = rules.day;
  cfg.backlightNight = rules.night;
  cfg.sleepEnabled = rules.sleep != 0;
  cfg.sleepStartMin = rules.sleepFrom;
  cfg.sleepEndMin = rules.sleepTo;
  Settings::set(cfg);  // Written to flash a few seconds after the last change.
}

void updateBacklight() {
  if (Remote::newRules(rules)) saveRules();
  tm t;
  const int minute = Net::localTime(t) ? t.tm_hour * 60 + t.tm_min : -1;
  const int want = screenLevel(rules, minute, static_cast<int32_t>(wakeUntilMs - millis()) > 0);
  if (asleep && want) redraw = true;
  if (asleep != !want) Log::printf("[panel] screen %s\n", want ? "on" : "asleep");
  asleep = !want;
  if (want != backlight) Display::setBrightness(backlight = want);
}

/**
 * @brief A message for while flash is being written, which stops the code that feeds the screen.
 * @details The screen then repeats the strips it already has. Every strip of this page is the same, so a repeated
 *          or misplaced one can't be seen. The progress bar is the whole page, filling from the left.
 */
void showSteady(const char *what, int percent = 0) {
  constexpr int STRIP = 20;  // BounceBus::LINES
  static_assert(H % STRIP == 0);
  canvas.fillRect(0, 0, W, STRIP, C::BG);
  canvas.fillRect(0, 0, W * percent / 100, STRIP, C::CARD2);
  canvas.setClipRect(0, 0, W, STRIP);
  text(what, W / 2, STRIP / 2, F::S, C::MUTED, td::middle_center);
  canvas.clearClipRect();
  auto *pixels = static_cast<uint8_t *>(canvas.getBuffer());
  constexpr size_t BYTES = W * STRIP * 2;  // 16 bits a pixel
  if (!pixels) return;
  for (int i = 1; i < H / STRIP; ++i) memcpy(pixels + i * BYTES, pixels, BYTES);
  showCanvas();
}

/** @brief A full-screen message, before ESP Fleet restarts the panel, or after an update failed. */
void showMessage(const char *title, const char *what) {
  Remote::setActive(false);
  canvas.fillScreen(C::BG);
  text(title, W / 2, H / 2 - 20, F::L, C::TEXT, td::middle_center);
  text(what, W / 2, H / 2 + 30, F::S, C::MUTED, td::middle_center);
  showCanvas();
  Display::setBrightness(backlight = rules.day);  // It may be asleep.
  redraw = true;  // If the update is refused, the page comes back.
}

const FleetConfig FLEET = {
    nullptr, nullptr, "CrowPanel", ESPFLEET_MARKER("crowpanel", PANEL_VERSION),
    [](int percent) {
      static int shown = -1;
      if (percent / 5 == shown) return;
      shown = percent / 5;
      Remote::setActive(false);
      Display::setBrightness(backlight = rules.day);  // It may be asleep.
      showSteady("Updating. Keep the power on.", percent);
      redraw = true;  // If the update is refused, the page comes back.
    },
    [](const char *title, const char *what) {
      showMessage(title, what);
      delay(2500);  // Long enough to read.
    },
    [](const char *code) {
      strlcpy(joinCode, code ? code : "", sizeof(joinCode));
      redraw = true;
    },
    HOSTNAME};

String statusJson() {
  const Remote::Stats s = Remote::stats();
  JsonDocument d;
  d["version"] = PANEL_VERSION;
  d["built"] = __DATE__ " " __TIME__;
  d["firmware"] = fleet_on_trial() ? "on trial" : "kept";
  d["sizeKB"] = sizeKB;
  d["slotKB"] = slotKB;
  d["server"] = serverUrl;
  d["online"] = Remote::online();
  d["pictures"] = s.frames;
  d["pictureBytes"] = s.lastBytes;
  d["drawMs"] = drawMs;
  d["refreshHz"] = refreshHz;
  uint32_t worstRefill = 0;
  const uint32_t lateRefills = Display::lateRefills(worstRefill);
  d["lateRefills"] = lateRefills;       // Since the last request; each is a wrong strip on the screen.
  d["usualRefill"] = Display::refillPercent();
  d["slowestRefill"] = worstRefill;     // Percent of the time allowed.
  d["tapMs"] = s.lastTapMs;
  d["failures"] = s.failures;
  d["rssi"] = Net::rssi();
  d["asleep"] = asleep;
  d["backlight"] = backlight;
  JsonObject screen = d["screen"].to<JsonObject>();  // The server takes these over if it has none of its own.
  screen["day"] = rules.day;
  screen["night"] = rules.night;
  screen["sleep"] = rules.sleep != 0;
  screen["from"] = rules.sleepFrom;
  screen["to"] = rules.sleepTo;
  d["upSeconds"] = millis() / 1000;
  d["freeHeap"] = ESP.getFreeHeap();
  d["leastFreeHeap"] = ESP.getMinFreeHeap();
  String out;
  serializeJson(d, out);
  return out;
}

/** @brief The panel's own addresses on port 80, beside ESP Fleet's. */
int answer(const FleetRequest &r, String &reply, const char *&type) {
  if (strcmp(r.method, "GET")) return 404;
  if (!strcmp(r.path, "/api/panel.json")) {
    reply = statusJson();
    return 200;
  }
  if (!strcmp(r.path, "/") || !strcmp(r.path, "/logs")) {
    type = "text/html; charset=utf-8";
    reply = String("<!doctype html><title>CrowPanel</title><p>CrowPanel " PANEL_VERSION "</p><p><a href='http://") + Net::ip() +
            ":" + TOOLS_PORT + "/logs'>Logs and Wi-Fi tests</a></p><p><a href='/api/panel.json'>Status</a></p>";
    return 200;
  }
  return 404;
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(300);
  Log::println("\n=== CrowPanel picture panel " PANEL_VERSION " ===");
  Log::println("crowpanel-thin-firmware");  // The updater before ESP Fleet only takes firmware with this in it.
  fleet_check_crash(FLEET);
  fleet_text({.key = "server", .title = "Picture panel address", .help = "The service that draws the pages.", .restart = true, .locked = true}, &serverUrl, 80, true);
  canvas.setColorDepth(16);
  canvas.setPsram(true);
  if (!Display::begin() || !canvas.createSprite(W, H)) Log::println("[setup] display problem");
  esp_register_shutdown_handler(Display::stop);  // Without it, every restart hangs and looks like a crash.
  state.page = Page::Wifi;
  showSteady("Connecting to Wi-Fi");

  sizeKB = ESP.getSketchSize() / 1024;
  slotKB = ESP.getFreeSketchSpace() / 1024;
  Log::begin();
  Log::bootReport();
  Settings::begin();
  loadRules();
  Display::setBrightness(backlight = rules.day);

  const SettingsData cfg = Settings::get();
  bool ok = false;
  if (cfg.wifiSsid.length()) ok = Net::begin(cfg.wifiSsid.c_str(), cfg.wifiPassword.c_str(), WIFI_CONNECT_TIMEOUT_MS);
  if (!ok) Net::begin(WIFI_SSID, WIFI_PASSWORD, WIFI_CONNECT_TIMEOUT_MS);
  Net::beginTime(POSIX_TZ);

  fleet_status([](JsonObject s) {
    s["backlight"] = backlight;
    s["asleep"] = asleep;
    s["server_answers"] = Remote::online();
    s["picture_ms"] = drawMs;
    s["failed_pictures"] = Remote::stats().failures;
  });
  fleet_paths([](JsonObject paths) {
    JsonObject get = paths["/api/panel.json"]["get"].to<JsonObject>();
    get["summary"] = "How the pictures and the screen are doing";
    get["responses"]["200"]["description"] = "Timings, brightness and sleep times";
  });
  fleet_begin();
  fleet_serve(answer);

  Log::registerRoutes(tools);
  NetTest::registerRoutes(tools);
  WifiScan::registerRoutes(tools);
  AirSurvey::registerRoutes(tools);
  tools.begin();
  if (MDNS.begin(WiFi.getHostname())) MDNS.addService("http", "tcp", 80);
  if (!Remote::begin(serverUrl.c_str())) Log::println("[setup] no memory for pictures");
}

void loop() {
  fleet_loop();
  tools.handleClient();
  if (due(lastTouch, CP_TOUCH_POLL_MS)) touch();
  if (Remote::networkAsked()) openNetwork(true);
  const bool online = Remote::online();
  if (online != wasOnline) {
    wasOnline = online;
    redraw = true;
  }
  // Pictures are drawn as they arrive; the panel's own pages once a second.
  if (!asleep && (redraw || (online && !netMode) || due(lastRender, CP_RENDER_MS))) render();
  if (due(lastSlow, 1000)) {
    static uint32_t count = 0, at = 0;
    const uint32_t n = Display::refreshes(), now = millis();
    refreshHz = (n - count) * 1000.0f / (now - at);
    count = n, at = now;
    updateBacklight();
    Net::maintain();
    WifiScan::poll();
    AirSurvey::poll();
    if (!netMode) Remote::setActive(!asleep && !NetTest::running() && !AirSurvey::active());
    Settings::flush();
  }
  if (due(lastFlush, 5000)) Log::flush();
  delay(2);
}
