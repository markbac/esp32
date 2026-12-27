/**
 * @file desk.cpp
 * @brief The network task behind the HOME and printer pages.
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

static constexpr uint32_t LIGHTS_MS = 3000, ROOM_MS = 30000, PING_MS = 5000, LOST_MS = 15000,
                          PRINTER_MS = 5000, PRINTER_LOST_MS = 30000;
static constexpr int8_t WAKE = -1, PRINTER_LIGHT = NUM_LIGHTS;

struct Cmd {
  int8_t light;  // a light's number, PRINTER_LIGHT, or WAKE
  bool on;
  bool adjust = false;  // set `ask` rather than switch
  bool turnsOn = false;  // it was off before
  LampAsk ask = {};
};
static SemaphoreHandle_t lock;
static QueueHandle_t cmds;
static volatile Open isOpen = Open::No;
// Guarded by lock.
static LightState lights[NUM_LIGHTS];
static int lampIndex = 0;
static LampState lamp;
static Room room;
static Pings pings;
static uint32_t replyMs = 0;
static bool replied = false;
static Printer printer;
static uint32_t printerMs = 0;
static bool printerReplied = false;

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
  const bool own = c.light == PRINTER_LIGHT;
  if (!http.begin(own ? LUMABOARD_URL "/api/printer/light" : LUMABOARD_URL "/api/lights/set")) return false;
  http.addHeader("Content-Type", "application/json");
  char body[128];
  if (own) snprintf(body, sizeof body, "{\"on\":%s}", c.on ? "true" : "false");
  else if (c.adjust) {
    int n = snprintf(body, sizeof body, "{\"entity\":\"%s\",", LIGHTS[c.light].id);
    char *p = body + n;
    const size_t left = sizeof body - n;
    const int v = c.ask.value;
    switch (c.ask.kind) {
      case LampAsk::Bright: snprintf(p, left, "\"brightness\":%d}", v); break;
      case LampAsk::White: snprintf(p, left, "\"white\":%d}", v); break;
      case LampAsk::Colour: snprintf(p, left, "\"rgb\":[%d,%d,%d]}", SWATCHES[v].r, SWATCHES[v].g, SWATCHES[v].b); break;
      case LampAsk::Effect: snprintf(p, left, "\"effect\":\"%s\"}", EFFECTS[v].name); break;
    }
  } else snprintf(body, sizeof body, "{\"entity\":\"%s\",\"on\":%s}", LIGHTS[c.light].id, c.on ? "true" : "false");
  int code = http.POST(body);
  // A refusal by Home Assistant comes back as 200 with "ok": false.
  JsonDocument doc;
  bool ok = code == 200 && !deserializeJson(doc, http.getString()) && (doc["ok"] | false);
  http.end();
  Serial.printf("# light %s %s: %s (%d)\n", own ? "Printer" : LIGHTS[c.light].name,
                c.adjust ? body : c.on ? "on" : "off", ok ? "done" : "refused", code);
  return ok;
}

/** The lights, with the office temperature or one lamp's settings (lampNo >= 0) as well. */
static bool readLights(bool withRoom, int lampNo = -1) {
  HTTPClient http;
  http.setConnectTimeout(3000);
  http.setTimeout(6000);
  String url = LUMABOARD_URL "/api/lights";
  if (withRoom) url += "?room=1";
  else if (lampNo >= 0) url += String("?detail=") + LIGHTS[lampNo].id;
  if (!http.begin(url)) return false;
  String body;
  if (http.GET() == 200) body = http.getString();
  http.end();
  Lock l;
  if (!parse(body.c_str(), lights, room, millis())) return false;
  if (lampNo >= 0 && lampNo == lampIndex) parseLamp(body.c_str(), LIGHTS[lampNo].id, lamp, millis());
  replyMs = millis();
  replied = true;
  return true;
}

static bool readPrinter() {
  HTTPClient http;
  http.setConnectTimeout(3000);
  http.setTimeout(6000);
  if (!http.begin(LUMABOARD_URL "/api/printer")) return false;
  String body;
  if (http.GET() == 200) body = http.getString();
  http.end();
  Lock l;
  if (!parsePrinter(body.c_str(), printer, millis())) return false;
  printerMs = millis();
  printerReplied = true;
  return true;
}

static void task(void *) {
  const bool haveBoard = LUMABOARD_URL[0] != 0;
  uint32_t lightsAt = 0, roomAt = 0, pingAt = 0, printerAt = 0;
  bool first = true, needRoom = true;
  for (;;) {
    Cmd c;
    if (xQueueReceive(cmds, &c, isOpen != Open::No ? pdMS_TO_TICKS(250) : portMAX_DELAY) == pdTRUE) {
      if (c.light >= 0) {
        if (!Net::connected() || !sendLight(c)) {
          Lock l;
          if (c.adjust && c.light == lampIndex) lamp.refused();
          if (!c.adjust || c.turnsOn) (c.light == PRINTER_LIGHT ? printer.light : lights[c.light]).refused();
        }
        // Look again straight away.
        if (c.light == PRINTER_LIGHT) printerAt = millis() - PRINTER_MS;
        else lightsAt = millis() - LIGHTS_MS;
      } else {
        first = true;
      }
      if (uxQueueMessagesWaiting(cmds)) continue;
    }
    const Open page = isOpen;
    if (page == Open::No) continue;
    if (!Net::connected()) {
      Lock l;
      pings = Pings();
      continue;
    }
    uint32_t now = millis();
    if (haveBoard && page == Open::Home && (first || now - lightsAt >= LIGHTS_MS)) {
      bool withRoom = first || needRoom || now - roomAt >= ROOM_MS;
      if (withRoom) {
        needRoom = !readLights(true);  // after a failure, ask again with the next poll
        roomAt = now;
      } else {
        readLights(false);
      }
      lightsAt = millis();
    }
    if (haveBoard && page == Open::Lamp && (first || now - lightsAt >= LIGHTS_MS)) {
      readLights(false, lampIndex);
      lightsAt = millis();
    }
    if (haveBoard && (first || now - printerAt >= PRINTER_MS) && !uxQueueMessagesWaiting(cmds)) {
      readPrinter();
      printerAt = millis();
    }
    if (page == Open::Home && (first || now - pingAt >= PING_MS) && !uxQueueMessagesWaiting(cmds)) {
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

void setOpen(Open page) {
  isOpen = page;
  if (page == Open::No) return;
  Cmd c = {WAKE, false};
  xQueueSend(cmds, &c, 0);
}

Snapshot get() {
  Lock l;
  Snapshot s;
  memcpy(s.lights, lights, sizeof lights);
  s.lampIndex = lampIndex;
  s.lamp = lamp;
  s.room = room;
  s.lost = !replied || millis() - replyMs > LOST_MS;
  s.net = pings.state(Net::connected());
  s.routerMs = pings.routerMs;
  s.printer = printer;
  s.printerAgeS = printerReplied ? (millis() - printerMs) / 1000 : 0;
  s.printerLost = !printerReplied || millis() - printerMs > PRINTER_LOST_MS;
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
void chooseLamp(int i) {
  Lock l;
  if (i != lampIndex) lamp = LampState();
  lampIndex = i;
}
void adjustLamp(const LampAsk &a) {
  Lock l;
  const int i = lampIndex;
  if (!usable(i) || !lamp.known) return;
  Cmd c = {(int8_t)i, true, true, !lights[i].on, a};
  if (xQueueSend(cmds, &c, 0) != pdTRUE) return;
  lamp.ask(a, millis());
  if (c.turnsOn) lights[i].ask(true, millis());
}
void tapPrinterLight() {
  Lock l;
  if (!printer.light.known || !printerReplied || millis() - printerMs > PRINTER_LOST_MS) return;
  Cmd c = {PRINTER_LIGHT, !printer.light.on};
  if (xQueueSend(cmds, &c, 0) == pdTRUE) printer.light.ask(c.on, millis());
}
void dismissPrint() {
  Lock l;
  if (!printer.active()) printer.dismissed = true;
}
bool printing() {
  Lock l;
  return printerReplied && printer.found && printer.active();
}
bool needsAttention() {
  Lock l;
  return printerReplied && printer.found && printer.attention;
}

}  // namespace Desk
