/**
 * @file desk.cpp
 * @brief The HOME page's network task.
 */
#include "desk.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <freertos/idf_additions.h>
#include <ping/ping_sock.h>

#include "../include/secrets.h"
#include "net.h"

#ifndef LUMABOARD_URL
#define LUMABOARD_URL ""  // no lights or temperature: the page still shows the network and clock
#endif

namespace Desk {

static constexpr uint32_t LIGHTS_MS = 3000, ROOM_MS = 30000, PING_MS = 5000, LOST_MS = 15000;

struct Cmd {
  int8_t light;  // -1 = just wake up
  bool on;
};
static SemaphoreHandle_t lock;
static QueueHandle_t cmds;
static volatile bool isOpen = false;
// Guarded by lock.
static LightState lights[NUM_LIGHTS];
static Room room;
static Pings pings;
static uint32_t replyMs = 0;
static bool replied = false;

struct Lock {
  Lock() { xSemaphoreTake(lock, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(lock); }
};

// ---------------------------------------------------------------- pings
static SemaphoreHandle_t pingDone;
static volatile int pingMs;
static void onReply(esp_ping_handle_t h, void *) {
  uint32_t ms = 0;
  esp_ping_get_profile(h, ESP_PING_PROF_TIMEGAP, &ms, sizeof ms);
  pingMs = ms;
}
static void onEnd(esp_ping_handle_t, void *) { xSemaphoreGive(pingDone); }

/** One ping: its time in ms, or -1. */
static int ping(IPAddress ip) {
  esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
  IP_ADDR4(&cfg.target_addr, ip[0], ip[1], ip[2], ip[3]);
  cfg.count = 1;
  cfg.timeout_ms = 1000;
  cfg.interval_ms = 10;
  esp_ping_callbacks_t cbs = {};
  cbs.on_ping_success = onReply;
  cbs.on_ping_end = onEnd;
  esp_ping_handle_t h;
  pingMs = -1;
  xSemaphoreTake(pingDone, 0);
  if (esp_ping_new_session(&cfg, &cbs, &h) != ESP_OK) return -1;
  esp_ping_start(h);
  xSemaphoreTake(pingDone, pdMS_TO_TICKS(3000));
  esp_ping_stop(h);
  esp_ping_delete_session(h);
  return pingMs;
}

// ---------------------------------------------------------------- LumaBoard
static bool sendLight(const Cmd &c) {
  HTTPClient http;
  http.setConnectTimeout(3000);
  http.setTimeout(6000);
  if (!http.begin(LUMABOARD_URL "/api/lights/set")) return false;
  http.addHeader("Content-Type", "application/json");
  char body[96];
  snprintf(body, sizeof body, "{\"entity\":\"%s\",\"on\":%s}", LIGHTS[c.light].id, c.on ? "true" : "false");
  int code = http.POST(body);
  // A refusal by Home Assistant comes back as 200 with "ok": false.
  JsonDocument doc;
  bool ok = code == 200 && !deserializeJson(doc, http.getString()) && (doc["ok"] | false);
  http.end();
  Serial.printf("# light %s %s: %s (%d)\n", LIGHTS[c.light].name, c.on ? "on" : "off", ok ? "done" : "refused", code);
  return ok;
}

static bool readLights(bool withRoom) {
  HTTPClient http;
  http.setConnectTimeout(3000);
  http.setTimeout(6000);
  if (!http.begin(withRoom ? LUMABOARD_URL "/api/lights?room=1" : LUMABOARD_URL "/api/lights")) return false;
  String body;
  if (http.GET() == 200) body = http.getString();
  http.end();
  Lock l;
  if (!parse(body.c_str(), lights, room, millis())) return false;
  replyMs = millis();
  replied = true;
  return true;
}

static void task(void *) {
  const bool haveBoard = LUMABOARD_URL[0] != 0;
  uint32_t lightsAt = 0, roomAt = 0, pingAt = 0;
  bool first = true, needRoom = true;
  for (;;) {
    Cmd c;
    if (xQueueReceive(cmds, &c, isOpen ? pdMS_TO_TICKS(250) : portMAX_DELAY) == pdTRUE) {
      if (c.light >= 0) {
        if (!Net::connected() || !sendLight(c)) {
          Lock l;
          lights[c.light].refused();
        }
        lightsAt = millis() - LIGHTS_MS;  // look again straight away
      } else {
        first = true;
      }
      if (uxQueueMessagesWaiting(cmds)) continue;
    }
    if (!isOpen) continue;
    if (!Net::connected()) {
      Lock l;
      pings = Pings();
      continue;
    }
    uint32_t now = millis();
    if (haveBoard && (first || now - lightsAt >= LIGHTS_MS)) {
      bool withRoom = first || needRoom || now - roomAt >= ROOM_MS;
      if (withRoom) {
        needRoom = !readLights(true);  // after a failure, ask again with the next poll
        roomAt = now;
      } else {
        readLights(false);
      }
      lightsAt = millis();
    }
    if ((first || now - pingAt >= PING_MS) && !uxQueueMessagesWaiting(cmds)) {
      int router = ping(WiFi.gatewayIP()), internet = ping(IPAddress(1, 1, 1, 1));
      Lock l;
      pings.add(router, internet);
      pingAt = millis();
    }
    first = false;
  }
}

void begin() {
  lock = xSemaphoreCreateMutex();
  pingDone = xSemaphoreCreateBinary();
  cmds = xQueueCreate(8, sizeof(Cmd));
  // Stack in PSRAM: internal memory is short, and this task never writes flash.
  if (xTaskCreateWithCaps(task, "desk", 8192, nullptr, 1, nullptr, MALLOC_CAP_SPIRAM) != pdPASS)
    Serial.println("# desk: task FAILED to start");
}

void setOpen(bool open) {
  isOpen = open;
  if (!open) return;
  Cmd c = {-1, false};
  xQueueSend(cmds, &c, 0);
}

Snapshot get() {
  Lock l;
  Snapshot s;
  memcpy(s.lights, lights, sizeof lights);
  s.room = room;
  s.lost = !replied || millis() - replyMs > LOST_MS;
  s.net = pings.state(Net::connected());
  s.routerMs = pings.routerMs;
  return s;
}

static void ask(int i, bool on) {  // lock held
  Cmd c = {(int8_t)i, on};
  if (xQueueSend(cmds, &c, 0) == pdTRUE) lights[i].ask(on, millis());
}
static bool usable(int i) { return lights[i].known && replied && millis() - replyMs <= LOST_MS; }

void tapLight(int i) {
  Lock l;
  if (usable(i)) ask(i, !lights[i].on);
}
void allOff() {
  Lock l;
  for (int i = 0; i < NUM_LIGHTS; i++)
    if (usable(i) && lights[i].on) ask(i, false);
}

}  // namespace Desk
