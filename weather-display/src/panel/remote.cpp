/**
 * @file    remote.cpp
 * @brief   Picture and tap tasks.
 */
#include "remote.h"

#include <HTTPClient.h>
#include <WiFiClient.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

#include "connectivity.h"
#include "log.h"

namespace {

constexpr size_t MAX_JPG = 256 * 1024;       ///< A usual page is about 50 KB.
constexpr uint32_t WAIT_S = 10;              ///< How long the server may hold a request while nothing changes.
constexpr uint32_t OFFLINE_AFTER_MS = 6000;  ///< Failing for this long counts as offline.

struct Tap {
  int16_t x, y;
  uint32_t atMs;
};

String base;
QueueHandle_t taps = nullptr;
SemaphoreHandle_t lock = nullptr;  ///< Guards everything below.
uint8_t *newest = nullptr;         ///< Latest complete picture.
size_t newestLen = 0;
char newestId[24] = "";
bool drawn = true;
bool everOk = false;
uint32_t failingSinceMs = 0;  ///< 0 = the last request was fine.
Remote::Stats stats_;
char rulesText[48] = "";      ///< As the server sent them, to notice a change.
ScreenRules rules;
bool rulesNew = false;
volatile bool active = true;
volatile bool askedNetwork = false;

struct Lock {
  Lock() { xSemaphoreTake(lock, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(lock); }
};

void result(bool ok) {
  Lock l;
  if (ok) {
    everOk = true;
    failingSinceMs = 0;
  } else {
    ++stats_.failures;
    if (!failingSinceMs) failingSinceMs = millis() | 1;
  }
}

/** @brief True if picture @p id ("boot-number") is older than the one held: the two tasks can finish out of order. */
bool older(const char *id) {
  const char *a = strchr(id, '-'), *b = strchr(newestId, '-');
  if (!a || !b || a - id != b - newestId || strncmp(id, newestId, a - id) != 0) return false;
  return strtoul(a + 1, nullptr, 10) < strtoul(b + 1, nullptr, 10);
}

/** @brief Read exactly @p len bytes, or give up after 5 s without any. */
bool readAll(WiFiClient &in, uint8_t *to, size_t len) {
  uint32_t last = millis();
  while (len) {
    const int n = in.read(to, min<size_t>(len, 4096));
    if (n > 0) {
      to += n;
      len -= n;
      last = millis();
    } else {
      if (!in.connected() || millis() - last > 5000) return false;
      delay(2);
    }
  }
  return true;
}

/** @brief Take in the X-Screen header, if it says something new. */
void takeRules(const String &text) {
  if (!text.length() || text.length() >= sizeof(rulesText)) return;
  Lock l;
  if (text == rulesText) return;
  strlcpy(rulesText, text.c_str(), sizeof(rulesText));
  if (parseScreenRules(rulesText, rules)) rulesNew = true;
  else Log::println("[panel] screen rules not understood");
}

/** @brief One request on a kept-open connection; takes in the picture if there is one. @p work is the task's own buffer. */
bool ask(HTTPClient &http, WiFiClient &client, bool post, const String &path, uint8_t *&work) {
  static const char *WANT[] = {"X-Frame", "X-Action", "X-Screen"};
  http.setReuse(true);
  http.setConnectTimeout(3000);
  http.setTimeout((WAIT_S + 4) * 1000);
  if (!http.begin(client, base + path)) return false;
  http.collectHeaders(WANT, 3);
  if (post) http.addHeader("X-Panel", "1");
  const int status = post ? http.POST("") : http.GET();
  bool ok = status == 204;
  if (status == 200) {
    const int len = http.getSize();
    ok = len > 0 && len <= static_cast<int>(MAX_JPG) && readAll(client, work, len);
    if (ok) {
      const String id = http.header("X-Frame");
      Lock l;
      if (!older(id.c_str())) {
        std::swap(work, newest);
        newestLen = len;
        strlcpy(newestId, id.c_str(), sizeof(newestId));
        drawn = false;
        ++stats_.frames;
        stats_.lastBytes = len;
      }
    }
  }
  if (ok && http.header("X-Action") == "network") askedNetwork = true;
  if (ok) takeRules(http.header("X-Screen"));
  http.end();
  if (!ok) {
    client.stop();
    Log::printf("[panel] %s: %d\n", post ? "tap" : "picture", status);
  }
  return ok;
}

void pictureTask(void *arg) {
  auto *work = static_cast<uint8_t *>(arg);
  HTTPClient http;
  WiFiClient client;
  for (;;) {
    if (!active) {
      client.stop();
      delay(100);
      continue;
    }
    String have;
    {
      Lock l;
      have = newestId;
    }
    const bool ok = Net::connected() && ask(http, client, false, "/frame?wait=" + String(WAIT_S) + "&have=" + have, work);
    result(ok);
    if (!ok) delay(2000);
  }
}

void tapTask(void *arg) {
  auto *work = static_cast<uint8_t *>(arg);
  HTTPClient http;
  WiFiClient client;
  Tap t;
  for (;;) {
    xQueueReceive(taps, &t, portMAX_DELAY);
    if (millis() - t.atMs > 3000) continue;  // Don't switch a light long after it was pressed.
    const String path = "/tap?x=" + String(t.x) + "&y=" + String(t.y);
    if (Net::connected() && ask(http, client, true, path, work)) {
      Lock l;
      stats_.lastTapMs = millis() - t.atMs;
    }
    // Never sent again after a failure: the server may have acted on it, and a second press would undo it.
  }
}

}  // namespace

namespace Remote {

bool begin(const char *server) {
  base = server;
  lock = xSemaphoreCreateMutex();
  taps = xQueueCreate(3, sizeof(Tap));
  newest = static_cast<uint8_t *>(ps_malloc(MAX_JPG));
  auto *a = static_cast<uint8_t *>(ps_malloc(MAX_JPG));
  auto *b = static_cast<uint8_t *>(ps_malloc(MAX_JPG));
  if (!lock || !taps || !newest || !a || !b) return false;
  return xTaskCreatePinnedToCore(pictureTask, "picture", 8192, a, 2, nullptr, 0) == pdPASS &&
         xTaskCreatePinnedToCore(tapTask, "tap", 8192, b, 3, nullptr, 0) == pdPASS;
}

void setActive(bool on) { active = on; }

bool online() {
  Lock l;
  return everOk && (!failingSinceMs || millis() - failingSinceMs < OFFLINE_AFTER_MS);
}

bool picture(bool again, void (*draw)(const uint8_t *, size_t)) {
  Lock l;
  if (!newestLen || (drawn && !again)) return false;
  drawn = true;
  draw(newest, newestLen);
  return true;
}

bool tap(int x, int y) {
  const Tap t{static_cast<int16_t>(x), static_cast<int16_t>(y), millis()};
  return xQueueSend(taps, &t, 0) == pdTRUE;
}

bool networkAsked() {
  if (!askedNetwork) return false;
  askedNetwork = false;
  return true;
}

bool newRules(ScreenRules &out) {
  Lock l;
  if (!rulesNew) return false;
  rulesNew = false;
  out = rules;
  return true;
}

Stats stats() {
  Lock l;
  return stats_;
}

}  // namespace Remote
