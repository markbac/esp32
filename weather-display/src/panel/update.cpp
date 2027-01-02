/**
 * @file    update.cpp
 * @brief   Firmware updates over Wi-Fi.
 */
#include "update.h"

#include <Preferences.h>
#include <Update.h>
#include <WiFi.h>
#include <esp_random.h>
#include <esp_ota_ops.h>

#include "log.h"

/** @brief Tell the Arduino start-up code to leave new firmware on trial; poll() decides. */
extern "C" bool verifyRollbackLater() { return true; }

namespace {

constexpr char MARK[] = "crowpanel-thin-firmware";  ///< Present in every build of this project, so nothing else is accepted.
constexpr size_t MARK_LEN = sizeof(MARK) - 1;
constexpr uint32_t KEEP_AFTER_MS = 30000, GIVE_UP_MS = 120000;

WebServer *srv = nullptr;
String key;  ///< 32 hex digits; empty if it couldn't be saved, which turns updates off.
void (*started)() = nullptr;
bool allowed = false, marked = false, done = false;
const char *problem = "";
char tail[MARK_LEN];  ///< End of the previous block: the mark may straddle two.
size_t tailLen = 0;
bool trial = false, checked = false;
uint32_t wifiSince = 0, offSince = 0;

bool keyOk() { return key.length() && srv->header("X-Update") == "1" && srv->authenticate("panel", key.c_str()); }

/** @brief The saved key, or a new one on the first start. */
void loadKey() {
  Preferences p;
  if (!p.begin("panel", false)) return;
  key = p.getString("key", "");
  if (key.length() != 32) {
    uint8_t raw[16];
    esp_fill_random(raw, sizeof(raw));
    char hex[33];
    for (size_t i = 0; i < sizeof(raw); ++i) snprintf(hex + 2 * i, 3, "%02x", raw[i]);
    key = p.putString("key", hex) == 32 ? hex : "";
    Log::println(key.length() ? "[update] made a new update key" : "[update] couldn't save an update key");
  }
  p.end();
}

bool contains(const uint8_t *data, size_t len) { return memmem(data, len, MARK, MARK_LEN) != nullptr; }

void lookForMark(const uint8_t *data, size_t len) {
  if (marked) return;
  uint8_t join[2 * MARK_LEN];
  const size_t head = min(len, MARK_LEN);
  memcpy(join, tail, tailLen);
  memcpy(join + tailLen, data, head);
  marked = contains(data, len) || contains(join, tailLen + head);
  if (len >= MARK_LEN) {
    memcpy(tail, data + len - MARK_LEN, MARK_LEN);
    tailLen = MARK_LEN;
  } else {  // Short block: keep the last MARK_LEN bytes of old tail + block.
    const size_t all = tailLen + len, drop = all > MARK_LEN ? all - MARK_LEN : 0;
    memcpy(tail, join + drop, all - drop);
    tailLen = all - drop;
  }
}

void fail(const char *why) {
  if (!*problem) problem = why;
  if (Update.isRunning()) Update.abort();
}

void receive() {
  HTTPUpload &up = srv->upload();
  if (up.status == UPLOAD_FILE_START) {
    done = marked = false;
    problem = "";
    tailLen = 0;
    allowed = keyOk();
    if (!allowed) return;
    if (trial) return fail("The present firmware is still on trial. Try again in a minute.");
    Log::println("[update] receiving firmware");
    if (started) started();
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) fail(Update.errorString());
  } else if (!allowed || *problem) {
    return;
  } else if (up.status == UPLOAD_FILE_WRITE) {
    lookForMark(up.buf, up.currentSize);
    if (Update.write(up.buf, up.currentSize) != up.currentSize) fail(Update.errorString());
  } else if (up.status == UPLOAD_FILE_END) {
    if (!marked) fail("That isn't firmware for this panel.");
    else if (!Update.end(true)) fail(Update.errorString());
    else done = true;
  } else {
    fail("The upload was cut off.");
  }
}

void finish() {
  if (!key.length()) return srv->send(503, "text/plain", "Updates are off: the panel couldn't save its key.\n");
  if (!keyOk()) return srv->requestAuthentication(DIGEST_AUTH, "panel");
  if (!done) {
    Log::printf("[update] refused: %s\n", *problem ? problem : "no file");
    srv->send(400, "text/plain", String(*problem ? problem : "No firmware file was sent.") + "\n");
    problem = "";
    return;
  }
  done = false;
  srv->send(200, "text/plain", "Installed. Restarting; kept after 30 seconds of Wi-Fi.\n");
  Log::println("[update] installed, restarting");
  Log::flush();
  delay(800);
  ESP.restart();
}

}  // namespace

namespace Update7 {

void registerRoutes(WebServer &server, void (*onStart)()) {
  srv = &server;
  loadKey();
  started = onStart;
  server.on("/update", HTTP_POST, finish, receive);
}

bool permitted() { return keyOk(); }

String id() {
  String mac = WiFi.macAddress();
  mac.replace(":", "");
  mac.toLowerCase();
  return mac;
}

void pollPairing() {
  static char line[8];
  static size_t n = 0;
  while (Serial.available()) {
    const char c = Serial.read();
    if (c != '\n') {
      if (n < sizeof(line)) line[n++] = c;  // A full buffer can't match, so long lines are ignored.
      continue;
    }
    // Straight to USB, not Log: the log is also shown on the web page and kept on the SD card.
    if (n == 4 && !memcmp(line, "pair", 4)) Serial.printf("\npair %s %s\n", id().c_str(), key.c_str());
    n = 0;
  }
}

void poll(bool wifi) {
  if (!checked) {
    checked = true;
    esp_ota_img_states_t s;
    trial = esp_ota_get_state_partition(esp_ota_get_running_partition(), &s) == ESP_OK && s == ESP_OTA_IMG_PENDING_VERIFY;
    offSince = wifiSince = millis();
    Log::printf("[update] %s (%s)\n", state(), MARK);  // Also keeps MARK in the firmware.
  }
  if (!trial) return;
  const uint32_t now = millis();
  (wifi ? offSince : wifiSince) = now;
  if (wifi && now - wifiSince >= KEEP_AFTER_MS) {
    trial = esp_ota_mark_app_valid_cancel_rollback() != ESP_OK;
    Log::printf("[update] new firmware %s\n", state());
  } else if (!wifi && now - offSince >= GIVE_UP_MS) {
    Log::println("[update] no Wi-Fi with the new firmware: going back");
    Log::flush();
    esp_ota_mark_app_invalid_rollback_and_reboot();
  }
}

const char *state() { return trial ? "on trial" : "kept"; }

}  // namespace Update7
