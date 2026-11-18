#include "wifi_diag.h"

#include <Arduino.h>
#include <algorithm>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <ping/ping_sock.h>

namespace WifiDiag {

// ================================================================== colours
static constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}
static const uint16_t BLACK = 0x0000, WHITE = 0xFFFF;
static const uint16_t GREY = rgb(150, 150, 150), DARK = rgb(52, 52, 52), DARKER = rgb(30, 30, 30);
static const uint16_t MID = rgb(100, 100, 100);
static const uint16_t GOOD = rgb(80, 200, 120), OK = rgb(255, 176, 0), BAD = rgb(240, 80, 70);

// ================================================================== shared state
static Page active = PAGE_COUNT;  // PAGE_COUNT = none open
// Wi-Fi power saving lets the radio doze between packets, which adds random delay to
// pings and slows downloads. It is turned off while any tool page is open.
static bool sleepWas = true, sleepOff = false;
static bool connected() { return WiFi.status() == WL_CONNECTED; }

// ------------------------------------------------------------------ RSSI history (always sampled)
static constexpr int RSSI_HIST = 120;  // one a second: two minutes
static int8_t rssiHist[RSSI_HIST];
static int rssiCount = 0, rssiHead = 0;

static void sampleRssi() {
  rssiHist[rssiHead] = connected() ? (int8_t)WiFi.RSSI() : -100;
  rssiHead = (rssiHead + 1) % RSSI_HIST;
  if (rssiCount < RSSI_HIST) rssiCount++;
}

// ------------------------------------------------------------------ live router ping (Connection page)
static esp_ping_handle_t livePing = nullptr;
static constexpr int LIVE_HIST = 20;
static volatile int16_t liveHist[LIVE_HIST];  // ms, -1 = lost
static volatile int liveCount = 0, liveHead = 0;

static void liveRecord(int16_t ms) {
  liveHist[liveHead] = ms;
  liveHead = (liveHead + 1) % LIVE_HIST;
  if (liveCount < LIVE_HIST) liveCount++;
}
static void onLiveOk(esp_ping_handle_t h, void *) {
  uint32_t ms = 0;
  esp_ping_get_profile(h, ESP_PING_PROF_TIMEGAP, &ms, sizeof ms);
  liveRecord((int16_t)min<uint32_t>(ms, 9999));
}
static void onLiveTimeout(esp_ping_handle_t, void *) { liveRecord(-1); }

static void livePingStart() {
  if (livePing || !connected()) return;
  IPAddress gw = WiFi.gatewayIP();
  esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
  IP_ADDR4(&cfg.target_addr, gw[0], gw[1], gw[2], gw[3]);
  cfg.count = ESP_PING_COUNT_INFINITE;
  cfg.interval_ms = 1000;
  cfg.timeout_ms = 1000;
  esp_ping_callbacks_t cbs = {};
  cbs.on_ping_success = onLiveOk;
  cbs.on_ping_timeout = onLiveTimeout;
  liveCount = liveHead = 0;
  if (esp_ping_new_session(&cfg, &cbs, &livePing) == ESP_OK) esp_ping_start(livePing);
  else livePing = nullptr;
}

static void livePingStop() {
  if (!livePing) return;
  esp_ping_stop(livePing);
  esp_ping_delete_session(livePing);
  livePing = nullptr;
}

// ------------------------------------------------------------------ scanning (Networks, Channels)
struct Net {
  char ssid[33];
  uint8_t bssid[6];
  uint8_t ch;
  int8_t rssi;
  uint8_t auth;
  bool own;        // same network name as ours
  bool joined;     // the access point we're connected to
};
static constexpr int MAX_NETS = 48;
static constexpr uint32_t SCAN_EVERY_MS = 20000;
static Net nets[MAX_NETS];
static int netCount = 0;
static uint32_t lastScanDone = 0, scanStarted = 0;
static bool scanning = false;

static void scanStart() {
  if (scanning) return;
  if (WiFi.scanNetworks(true, true) == WIFI_SCAN_FAILED) return;
  scanning = true;
  scanStarted = millis();
}

static void scanPoll() {
  if (!scanning) return;
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) {
    if (millis() - scanStarted > 15000) {  // give up on a stuck scan
      WiFi.scanDelete();
      scanning = false;
    }
    return;
  }
  scanning = false;
  if (n < 0) return;
  String mySsid = connected() ? WiFi.SSID() : "";
  uint8_t myBssid[6] = {};
  if (connected()) memcpy(myBssid, WiFi.BSSID(), 6);
  netCount = 0;
  for (int i = 0; i < n && netCount < MAX_NETS; i++) {
    Net &x = nets[netCount++];
    strlcpy(x.ssid, WiFi.SSID(i).c_str(), sizeof x.ssid);
    memcpy(x.bssid, WiFi.BSSID(i), 6);
    x.ch = WiFi.channel(i);
    x.rssi = WiFi.RSSI(i);
    x.auth = WiFi.encryptionType(i);
    x.own = x.ssid[0] && mySsid.length() && mySsid == x.ssid;
    x.joined = connected() && memcmp(x.bssid, myBssid, 6) == 0;
  }
  WiFi.scanDelete();
  // Strongest first.
  std::sort(nets, nets + netCount, [](const Net &a, const Net &b) { return a.rssi > b.rssi; });
  lastScanDone = millis();
  int own = 0;
  for (int i = 0; i < netCount; i++) own += nets[i].own;
  Serial.printf("# scan: %d networks (%d of them yours) in %lu ms\n", netCount, own, lastScanDone - scanStarted);
}

// ------------------------------------------------------------------ tests (own task)
struct PingResult {
  uint16_t sent = 0, recv = 0;
  float minMs = 0, avgMs = 0, medMs = 0, maxMs = 0, jitterMs = 0;
  float loss() const { return sent ? 100.0f * (sent - recv) / sent : 0; }
};
struct TestResults {
  volatile uint8_t step = 0;  // 0 idle, 1 router, 2 internet, 3 dns, 4 download, 5 done
  PingResult router, internet;
  int dnsMs = -1, dnsFails = 0;
  float mbps = -1;
  uint32_t finishedMs = 0;
  char error[48] = "";
  char source[24] = "";
};
static TestResults tests;
static TaskHandle_t testTask = nullptr;

// Blocking ping run, called from the test task.
struct PingRun {
  SemaphoreHandle_t done;
  float rtts[64];
  int n;
  uint16_t sent;
};
static void runOk(esp_ping_handle_t h, void *arg) {
  auto *r = (PingRun *)arg;
  uint32_t ms = 0;
  esp_ping_get_profile(h, ESP_PING_PROF_TIMEGAP, &ms, sizeof ms);
  if (r->n < 64) r->rtts[r->n++] = ms;
  r->sent++;
}
static void runTimeout(esp_ping_handle_t, void *arg) { ((PingRun *)arg)->sent++; }
static void runEnd(esp_ping_handle_t, void *arg) { xSemaphoreGive(((PingRun *)arg)->done); }

static PingResult pingBlocking(IPAddress ip, int count) {
  PingResult res;
  static PingRun run;
  run.done = xSemaphoreCreateBinary();
  run.n = 0;
  run.sent = 0;
  esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
  IP_ADDR4(&cfg.target_addr, ip[0], ip[1], ip[2], ip[3]);
  cfg.count = count;
  cfg.interval_ms = 100;
  cfg.timeout_ms = 1000;
  esp_ping_callbacks_t cbs = {};
  cbs.cb_args = &run;
  cbs.on_ping_success = runOk;
  cbs.on_ping_timeout = runTimeout;
  cbs.on_ping_end = runEnd;
  esp_ping_handle_t h;
  if (esp_ping_new_session(&cfg, &cbs, &h) == ESP_OK) {
    esp_ping_start(h);
    xSemaphoreTake(run.done, pdMS_TO_TICKS(count * 1200 + 2000));
    esp_ping_stop(h);
    esp_ping_delete_session(h);
  }
  vSemaphoreDelete(run.done);
  res.sent = max<uint16_t>(run.sent, count);
  res.recv = run.n;
  if (run.n) {
    float sum = 0, jit = 0;
    res.minMs = res.maxMs = run.rtts[0];
    for (int i = 0; i < run.n; i++) {
      sum += run.rtts[i];
      res.minMs = min(res.minMs, run.rtts[i]);
      res.maxMs = max(res.maxMs, run.rtts[i]);
      if (i) jit += fabsf(run.rtts[i] - run.rtts[i - 1]);
    }
    res.avgMs = sum / run.n;
    res.jitterMs = run.n > 1 ? jit / (run.n - 1) : 0;
    // Median: one slow reply can't drag the headline figure up.
    float sorted[64];
    memcpy(sorted, run.rtts, run.n * sizeof(float));
    std::sort(sorted, sorted + run.n);
    res.medMs = run.n % 2 ? sorted[run.n / 2] : (sorted[run.n / 2 - 1] + sorted[run.n / 2]) / 2;
  }
  return res;
}

// Download speed. The Arduino framework's TCP receive window is only 5.7 KB, so one
// connection tops out at window / round-trip (about 3 Mbps at 14 ms) whatever the
// Wi-Fi can do. Several plain-HTTP streams in parallel get past that.
// 4 on the stock framework (6 was slower and ran the C6 out of memory). Builds with
// a larger TCP window need fewer; set WIFI_DIAG_DL_STREAMS in build_flags.
#ifndef WIFI_DIAG_DL_STREAMS
#define WIFI_DIAG_DL_STREAMS 4
#endif
static constexpr int DL_STREAMS = WIFI_DIAG_DL_STREAMS;
static constexpr uint32_t DL_MS = 6000;
static volatile uint32_t dlBytes = 0;
static volatile bool dlStop = false;
static volatile int dlRunning = 0, dlConnected = 0, dlLastCode = 0;
static portMUX_TYPE dlMux = portMUX_INITIALIZER_UNLOCKED;

static void dlStreamFn(void *arg) {
  const char *url = (const char *)arg;
  {
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(4000);
    if (http.begin(client, url)) {
      int code = http.GET();
      dlLastCode = code;
      if (code == 200) {
        portENTER_CRITICAL(&dlMux);
        dlConnected++;
        portEXIT_CRITICAL(&dlMux);
        WiFiClient *s = http.getStreamPtr();
        uint8_t buf[1460];
        while (!dlStop && (s->connected() || s->available())) {
          int a = s->available();
          if (a > 0) {
            int n = s->read(buf, min(a, (int)sizeof buf));
            if (n > 0) {
              portENTER_CRITICAL(&dlMux);
              dlBytes += n;
              portEXIT_CRITICAL(&dlMux);
            }
          } else {
            delay(1);
          }
        }
      }
      http.end();
    }
  }
  portENTER_CRITICAL(&dlMux);
  dlRunning--;
  portEXIT_CRITICAL(&dlMux);
  vTaskDelete(nullptr);
}

static bool parallelDownload(const char *url, const char *label) {
  strlcpy(tests.source, label, sizeof tests.source);
  dlBytes = 0;
  dlStop = false;
  dlConnected = 0;
  dlLastCode = 0;
  dlRunning = DL_STREAMS;
  for (int i = 0; i < DL_STREAMS; i++) {
    if (xTaskCreate(dlStreamFn, "wifidiag_dl", 6144, (void *)url, 1, nullptr) != pdPASS) {
      portENTER_CRITICAL(&dlMux);
      dlRunning--;
      portEXIT_CRITICAL(&dlMux);
    }
  }
  // Time from the first byte, so connection set-up doesn't count against the speed.
  uint32_t start = millis(), t0 = 0, b0 = 0;
  tests.mbps = 0;
  while (dlRunning > 0) {
    uint32_t now = millis();
    if (!t0 && dlBytes > 0) {
      t0 = now;
      b0 = dlBytes;
    }
    if (t0 && now - t0 >= DL_MS) break;
    if (!t0 && now - start > 6000) break;  // nothing arrived
    if (t0) tests.mbps = (dlBytes - b0) * 8.0f / 1000.0f / max<uint32_t>(1, now - t0);
    delay(100);
  }
  if (t0) tests.mbps = (dlBytes - b0) * 8.0f / 1000.0f / max<uint32_t>(1, millis() - t0);
  dlStop = true;
  for (int i = 0; i < 100 && dlRunning > 0; i++) delay(50);  // let the streams close
  snprintf(tests.source, sizeof tests.source, "%s x%d", label, dlConnected);
  if (!t0) snprintf(tests.error, sizeof tests.error, "%s: HTTP %d", label, dlLastCode);
  return t0 != 0;
}

// Single HTTPS stream, used only if plain HTTP is blocked.
static bool downloadTest(const char *url, bool secure, const char *label) {
  WiFiClient plain;
  WiFiClientSecure tls;
  if (secure) tls.setInsecure();  // only measuring throughput
  HTTPClient http;
  http.setTimeout(5000);
  strlcpy(tests.source, label, sizeof tests.source);
  if (!(secure ? http.begin(tls, url) : http.begin(plain, url))) {
    snprintf(tests.error, sizeof tests.error, "%s: CONNECT FAILED", label);
    return false;
  }
  int code = http.GET();
  if (code != 200) {
    snprintf(tests.error, sizeof tests.error, "%s: HTTP %d", label, code);
    http.end();
    return false;
  }
  WiFiClient *s = http.getStreamPtr();
  static uint8_t buf[8192];
  uint32_t bytes = 0, t0 = millis();
  tests.mbps = 0;
  while (millis() - t0 < 6000 && (s->connected() || s->available())) {
    int a = s->available();
    if (a > 0) bytes += s->read(buf, min(a, (int)sizeof buf));
    else delay(1);
    tests.mbps = bytes * 8.0f / 1000.0f / max<uint32_t>(1, millis() - t0);
  }
  tests.mbps = bytes * 8.0f / 1000.0f / max<uint32_t>(1, millis() - t0);
  http.end();
  return bytes > 0;
}

static void testTaskFn(void *) {
  tests.error[0] = 0;
  tests.step = 1;
  tests.router = pingBlocking(WiFi.gatewayIP(), 30);

  tests.step = 2;
  tests.internet = pingBlocking(IPAddress(1, 1, 1, 1), 30);

  tests.step = 3;
  static const char *names[] = {"www.google.com", "www.bbc.co.uk", "www.cloudflare.com", "github.com"};
  uint32_t total = 0;
  int ok = 0;
  tests.dnsFails = 0;
  for (const char *n : names) {
    IPAddress ip;
    uint32_t t0 = millis();
    if (WiFi.hostByName(n, ip) == 1) {
      total += millis() - t0;
      ok++;
    } else {
      tests.dnsFails++;
    }
  }
  tests.dnsMs = ok ? total / ok : -1;

  tests.step = 4;
  tests.error[0] = 0;
  if (!parallelDownload("http://speed.cloudflare.com/__down?bytes=50000000", "CLOUDFLARE")) {
    tests.error[0] = 0;
    downloadTest("https://speed.cloudflare.com/__down?bytes=25000000", true, "CLOUDFLARE HTTPS");
  }

  tests.step = 5;
  tests.finishedMs = millis();
  if (active == PAGE_COUNT && sleepOff) {  // tools were closed mid-test
    WiFi.setSleep(sleepWas);
    sleepOff = false;
  }
  Serial.printf("# tests: router median %.1f ms (avg %.1f, jitter %.1f, loss %.0f%%), internet median %.1f ms (avg %.1f, jitter %.1f, loss %.0f%%), "
                "dns %d ms (%d failed), download %.1f Mbps from %s%s%s\n",
                tests.router.medMs, tests.router.avgMs, tests.router.jitterMs, tests.router.loss(),
                tests.internet.medMs, tests.internet.avgMs,
                tests.internet.jitterMs, tests.internet.loss(), tests.dnsMs, tests.dnsFails, tests.mbps, tests.source,
                tests.error[0] ? ", error: " : "", tests.error);
  testTask = nullptr;
  vTaskDelete(nullptr);
}

static void testsStart() {
  if (testTask || !connected()) return;
  tests.router = tests.internet = PingResult();
  tests.dnsMs = -1;
  tests.mbps = -1;
  xTaskCreate(testTaskFn, "wifidiag_tests", 12288, nullptr, 1, &testTask);
}

// ================================================================== public control
void poll() {
  static uint32_t lastSample = 0;
  uint32_t now = millis();
  if (now - lastSample >= 1000) {
    lastSample = now;
    sampleRssi();
  }
  scanPoll();
  if ((active == NETWORKS || active == CHANNELS) && !scanning &&
      (lastScanDone == 0 || now - lastScanDone > SCAN_EVERY_MS))
    scanStart();
  if (active == CONNECTION && !livePing) livePingStart();
}

void enter(Page p) {
  active = p;
  if (!sleepOff) {
    sleepWas = WiFi.getSleep();
    WiFi.setSleep(false);
    sleepOff = true;
  }
  if (p != CONNECTION) livePingStop();
  if (p == TESTS && !testTask && (tests.step == 0 || millis() - tests.finishedMs > 30000)) testsStart();
  // Pings and scans are started from poll(), after the page's first draw.
}

void debugCommand(char c) {
  if (c != 'p' || !connected()) return;
  bool was = WiFi.getSleep();
  for (int round = 0; round < 2; round++) {
    for (bool sleep : {true, false}) {
      WiFi.setSleep(sleep);
      delay(500);
      PingResult r = pingBlocking(WiFi.gatewayIP(), 50);
      Serial.printf("# ping A/B: power save %s: median %.1f, avg %.1f ms, min %.0f, max %.0f, jitter %.1f, loss %.0f%%\n",
                    sleep ? "ON " : "OFF", r.medMs, r.avgMs, r.minMs, r.maxMs, r.jitterMs, r.loss());
    }
  }
  WiFi.setSleep(was);
}

void leave() {
  active = PAGE_COUNT;
  livePingStop();
  if (sleepOff && !testTask) {  // a running test restores it when it finishes
    WiFi.setSleep(sleepWas);
    sleepOff = false;
  }
}

// ================================================================== drawing helpers
static void text(U8G2_FOR_ADAFRUIT_GFX &u, const uint8_t *font, uint16_t col, int x, int y, const char *s) {
  u.setFont(font);
  u.setForegroundColor(col);
  u.setCursor(x, y);
  u.print(s);
}
static int textW(U8G2_FOR_ADAFRUIT_GFX &u, const uint8_t *font, const char *s) {
  u.setFont(font);
  return u.getUTF8Width(s);
}
static void textR(U8G2_FOR_ADAFRUIT_GFX &u, const uint8_t *font, uint16_t col, int xr, int y, const char *s) {
  text(u, font, col, xr - textW(u, font, s), y, s);
}
// Copy s into out, shortened with ".." to fit maxW pixels.
static void fit(U8G2_FOR_ADAFRUIT_GFX &u, const uint8_t *font, const char *s, int maxW, char *out, size_t n) {
  strlcpy(out, s, n);
  if (textW(u, font, out) <= maxW) return;
  for (int len = strlen(out); len > 0; len--) {
    out[len] = 0;
    char tmp[40];
    snprintf(tmp, sizeof tmp, "%s..", out);
    if (textW(u, font, tmp) <= maxW) {
      strlcpy(out, tmp, n);
      return;
    }
  }
}
static uint16_t rssiCol(int r) { return r >= -60 ? GOOD : r >= -72 ? OK : BAD; }
static const char *rssiWord(int r) {
  if (r >= -55) return "EXCELLENT";
  if (r >= -65) return "GOOD";
  if (r >= -72) return "FAIR";
  return "POOR";
}
// Small 4-bar signal icon.
static void bars(Adafruit_GFX &g, int x, int y, int rssi) {
  int lit = rssi >= -55 ? 4 : rssi >= -65 ? 3 : rssi >= -72 ? 2 : rssi >= -82 ? 1 : 0;
  for (int i = 0; i < 4; i++) {
    int bh = 3 + i * 3;
    g.fillRect(x + i * 4, y - bh, 3, bh, i < lit ? rssiCol(rssi) : DARK);
  }
}
static void header(Adafruit_GFX &g, U8G2_FOR_ADAFRUIT_GFX &u, int w, const char *title, const char *right) {
  text(u, u8g2_font_helvB10_tr, WHITE, 6, 15, title);
  if (right) {
    // Narrow screens (240 px): fall back to a smaller font rather than overlap the title.
    int room = w - 12 - textW(u, u8g2_font_helvB10_tr, title) - 8;
    const uint8_t *f = textW(u, u8g2_font_helvR08_tr, right) <= room ? u8g2_font_helvR08_tr : u8g2_font_5x7_tr;
    textR(u, f, GREY, w - 6, 14, right);
  }
  g.drawFastHLine(6, 20, w - 12, DARK);
}
static void timeBar(Adafruit_GFX &g, int w, int h, float left) {
  if (left < 0) return;
  g.fillRect(6, h - 4, w - 12, 2, DARKER);
  g.fillRect(6, h - 4, (int)((w - 12) * constrain(left, 0.0f, 1.0f)), 2, GREY);
}
static const char *authShort(uint8_t a) {
  switch (a) {
    case WIFI_AUTH_OPEN: return "OPEN";
    case WIFI_AUTH_WEP: return "WEP";
    case WIFI_AUTH_WPA_PSK: return "WPA";
    case WIFI_AUTH_WPA2_PSK: return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK: return "WPA2";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "ENT";
    case WIFI_AUTH_WPA3_PSK: return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA3";
    default: return "";
  }
}

// ================================================================== pages
static void drawConnection(Adafruit_GFX &g, U8G2_FOR_ADAFRUIT_GFX &u, int w, int h) {
  bool up = connected();
  char buf[48];
  wifi_ap_record_t ap = {};
  bool haveAp = up && esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
  if (haveAp)
    snprintf(buf, sizeof buf, "CH %d  %s  %s", ap.primary, ap.primary > 14 ? "5 GHZ" : "2.4 GHZ",
             ap.phy_11ax ? "WI-FI 6" : ap.phy_11n ? "WI-FI 4" : "");
  header(g, u, w, up ? WiFi.SSID().c_str() : "NOT CONNECTED", haveAp ? buf : nullptr);

  int rssi = up ? WiFi.RSSI() : -100;
  snprintf(buf, sizeof buf, "%d", rssi);
  text(u, u8g2_font_logisoso38_tn, WHITE, 6, 66, buf);
  int x = 10 + textW(u, u8g2_font_logisoso38_tn, buf);
  text(u, u8g2_font_helvB10_tr, WHITE, x, 46, "dBm");
  if (up) text(u, u8g2_font_helvB08_tr, rssiCol(rssi), x, 64, rssiWord(rssi));

  // Live router ping.
  int n = liveCount, lost = 0, sum = 0, ok = 0, last = -2;
  for (int i = 0; i < n; i++) {
    int v = liveHist[(liveHead - n + i + LIVE_HIST) % LIVE_HIST];
    if (v < 0) lost++;
    else { sum += v; ok++; }
    last = v;
  }
  // Right-hand column; moves left on narrow screens so the widest line fits.
  int px = min(w / 2 + 36, w - 6 - textW(u, u8g2_font_helvR08_tr, "AVG 999  LOSS 100%"));
  text(u, u8g2_font_helvB08_tr, GREY, px, 34, "ROUTER PING");
  if (last == -2) strcpy(buf, "...");
  else if (last < 0) strcpy(buf, "LOST");
  else snprintf(buf, sizeof buf, "%d MS", last);
  text(u, u8g2_font_logisoso20_tr, last == -1 ? BAD : WHITE, px, 60, buf);
  if (n) {
    snprintf(buf, sizeof buf, "AVG %d  LOSS %d%%", ok ? sum / ok : 0, lost * 100 / n);
    text(u, u8g2_font_helvR08_tr, GREY, px, 74, buf);
  }

  // Signal history, -30 (top) to -90 dBm (bottom).
  int cx = 6, cy = 84, cw = w - 12, ch = h - cy - 26;
  g.drawRect(cx, cy, cw, ch, DARK);
  for (int db = -40; db >= -80; db -= 10) {
    int y = cy + (-30 - db) * (ch - 1) / 60;
    for (int xx = cx + 2; xx < cx + cw - 2; xx += 4) g.drawPixel(xx, y, DARK);
  }
  int prevX = -1, prevY = 0;
  for (int i = 0; i < rssiCount; i++) {
    int v = constrain((int)rssiHist[(rssiHead - rssiCount + i + RSSI_HIST) % RSSI_HIST], -90, -30);
    int xx = cx + cw - 1 - (rssiCount - 1 - i) * (cw - 2) / (RSSI_HIST - 1);
    int yy = cy + (-30 - v) * (ch - 1) / 60;
    if (prevX >= 0) g.drawLine(prevX, prevY, xx, yy, WHITE);
    prevX = xx;
    prevY = yy;
  }
  text(u, u8g2_font_helvR08_tr, GREY, cx + 3, cy + 10, "-30");
  text(u, u8g2_font_helvR08_tr, GREY, cx + 3, cy + ch - 3, "-90");
  textR(u, u8g2_font_helvR08_tr, GREY, cx + cw - 3, cy + ch - 3, "2 MIN");

  int fy = h - 10;
  if (haveAp) {
    snprintf(buf, sizeof buf, "AP %02X:%02X:%02X:%02X:%02X:%02X", ap.bssid[0], ap.bssid[1], ap.bssid[2],
             ap.bssid[3], ap.bssid[4], ap.bssid[5]);
    text(u, u8g2_font_helvR08_tr, GREY, 6, fy, buf);
  }
  if (up) textR(u, u8g2_font_helvR08_tr, GREY, w - 6, fy, WiFi.localIP().toString().c_str());
}

static void drawNetworks(Adafruit_GFX &g, U8G2_FOR_ADAFRUIT_GFX &u, int w, int h) {
  char right[40], buf[48];
  if (lastScanDone == 0) strcpy(right, scanning ? "SCANNING..." : "");
  else snprintf(right, sizeof right, "%d FOUND  %s%lus AGO", netCount, scanning ? "SCANNING  " : "",
                (millis() - lastScanDone) / 1000);
  header(g, u, w, "NETWORKS", right);
  if (netCount == 0) {
    text(u, u8g2_font_helvR08_tr, GREY, 6, 40, scanning || lastScanDone == 0 ? "Scanning..." : "No networks found");
    return;
  }

  // Rows; if they don't all fit, page through them every 4 seconds.
  const int rowH = 15, top = 24;
  int rows = max(1, (h - top - 8) / rowH);
  int pages = (netCount + rows - 1) / rows;
  int pg = pages > 1 ? (millis() / 4000) % pages : 0;
  if (pages > 1) {
    snprintf(buf, sizeof buf, "%d/%d", pg + 1, pages);
    textR(u, u8g2_font_helvR08_tr, GREY, w - 6, h - 8, buf);
  }
  const int colCh = w - 96, colBars = w - 66, colDb = w - 6;
  for (int r = 0; r < rows; r++) {
    int i = pg * rows + r;
    if (i >= netCount) break;
    const Net &x = nets[i];
    int y = top + r * rowH + 11;
    uint16_t col = x.own ? WHITE : GREY;
    if (x.joined) g.fillCircle(9, y - 4, 2, GOOD);
    char name[40];
    fit(u, u8g2_font_helvR08_tr, x.ssid[0] ? x.ssid : "(hidden)", colCh - 24 - 40, name, sizeof name);
    text(u, x.own ? u8g2_font_helvB08_tr : u8g2_font_helvR08_tr, col, 16, y, name);
    textR(u, u8g2_font_helvR08_tr, x.auth == WIFI_AUTH_OPEN ? OK : MID, colCh - 8, y, authShort(x.auth));
    snprintf(buf, sizeof buf, "%d", x.ch);
    textR(u, u8g2_font_helvR08_tr, col, colCh + 16, y, buf);
    bars(g, colBars, y, x.rssi);
    snprintf(buf, sizeof buf, "%d", x.rssi);
    textR(u, u8g2_font_helvR08_tr, col, colDb, y, buf);
  }
}

// Draw one band's channel bars into [x0, x0+bw) x [top, bottom).
static void channelBand(Adafruit_GFX &g, U8G2_FOR_ADAFRUIT_GFX &u, int x0, int bw, int top, int bottom,
                        const uint8_t *chans, int nch, int myCh, int bestCh) {
  int maxCount = 1;
  int counts[64] = {}, strongest[64];
  for (int c = 0; c < nch; c++) strongest[c] = -100;
  for (int i = 0; i < netCount; i++)
    for (int c = 0; c < nch; c++)
      if (nets[i].ch == chans[c]) {
        counts[c]++;
        strongest[c] = max(strongest[c], (int)nets[i].rssi);
      }
  for (int c = 0; c < nch; c++) maxCount = max(maxCount, counts[c]);
  int slot = bw / nch, barW = max(3, slot - 4);
  int labelY = bottom, barBottom = bottom - 12, barTop = top + 10;
  char buf[8];
  for (int c = 0; c < nch; c++) {
    int x = x0 + c * slot + (slot - barW) / 2;
    int bh = counts[c] ? max(2, (barBottom - barTop) * counts[c] / maxCount) : 0;
    g.fillRect(x, barBottom - (barBottom - barTop), barW, barBottom - barTop, DARKER);
    if (bh) g.fillRect(x, barBottom - bh, barW, bh, rssiCol(strongest[c]));
    if (counts[c]) {
      snprintf(buf, sizeof buf, "%d", counts[c]);
      int tw = textW(u, u8g2_font_helvR08_tr, buf);
      text(u, u8g2_font_helvR08_tr, WHITE, x + (barW - tw) / 2, barBottom - bh - 2, buf);
    }
    snprintf(buf, sizeof buf, "%d", chans[c]);
    int tw = textW(u, u8g2_font_helvR08_tr, buf);
    uint16_t lc = chans[c] == myCh ? WHITE : chans[c] == bestCh ? GOOD : GREY;
    text(u, chans[c] == myCh ? u8g2_font_helvB08_tr : u8g2_font_helvR08_tr, lc, x + (barW - tw) / 2, labelY, buf);
    if (chans[c] == myCh) g.drawFastHLine(x, labelY + 2, barW, WHITE);
  }
}

static void drawChannels(Adafruit_GFX &g, U8G2_FOR_ADAFRUIT_GFX &u, int w, int h) {
  // WiFi.channel() reports the channel being scanned during a scan; ask the driver instead.
  wifi_ap_record_t ap = {};
  int myCh = connected() && esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.primary : 0;
  // Least crowded of 1/6/11: overlapping networks within 4 channels, weighted by signal power.
  int best = 0;
  float bestScore = 1e30f;
  for (int c : {1, 6, 11}) {
    float score = 0;
    for (int i = 0; i < netCount; i++) {
      if (nets[i].joined || nets[i].ch > 14) continue;
      int d = abs(nets[i].ch - c);
      if (d <= 4) score += powf(10, nets[i].rssi / 10.0f) * (5 - d) / 5.0f;
    }
    if (score < bestScore) {
      bestScore = score;
      best = c;
    }
  }
  char right[40];
  if (lastScanDone == 0) strcpy(right, "SCANNING...");
  else snprintf(right, sizeof right, "YOU: CH %d   QUIETEST: CH %d", myCh, best);
  header(g, u, w, "CHANNELS", right);

  // 2.4 GHz always; 5 GHz section only if any 5 GHz networks were seen (C5 board).
  static const uint8_t ch24[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13};
  uint8_t ch5[40];
  int n5 = 0;
  for (int i = 0; i < netCount; i++) {
    if (nets[i].ch <= 14) continue;
    bool seen = false;
    for (int k = 0; k < n5; k++) seen |= ch5[k] == nets[i].ch;
    if (!seen && n5 < 40) ch5[n5++] = nets[i].ch;
  }
  std::sort(ch5, ch5 + n5);
  int top = 24, bottom = h - 18;  // leave room for the page dots
  if (n5 == 0) {
    channelBand(g, u, 6, w - 12, top, bottom, ch24, 13, myCh, best);
    text(u, u8g2_font_helvR08_tr, GREY, 6, top + 8, "2.4 GHZ   NETWORKS PER CHANNEL");
  } else {
    int mid = top + (bottom - top) / 2;
    text(u, u8g2_font_helvR08_tr, GREY, 6, top + 8, "2.4 GHZ");
    channelBand(g, u, 6, w - 12, top, mid - 2, ch24, 13, myCh, best);
    text(u, u8g2_font_helvR08_tr, GREY, 6, mid + 10, "5 GHZ");
    channelBand(g, u, 6, w - 12, mid + 2, bottom, ch5, n5, myCh, 0);
  }
}

static void testRow(Adafruit_GFX &g, U8G2_FOR_ADAFRUIT_GFX &u, int w, int y, const char *label, bool running,
                    bool done, uint16_t dot, const char *main, const char *detail) {
  g.fillCircle(10, y - 4, 3, running ? GREY : done ? dot : DARK);
  text(u, u8g2_font_helvB08_tr, running || done ? WHITE : GREY, 18, y, label);
  if (running) text(u, u8g2_font_helvR08_tr, GREY, 96, y, "testing...");
  if (!done) return;
  text(u, u8g2_font_helvB10_tr, WHITE, 96, y, main);
  if (!detail) return;
  // Detail to the right, or under the figure when the screen is too narrow.
  bool fits = 96 + textW(u, u8g2_font_helvB10_tr, main) + 8 <= w - 6 - textW(u, u8g2_font_helvR08_tr, detail);
  if (fits) textR(u, u8g2_font_helvR08_tr, GREY, w - 6, y, detail);
  else text(u, u8g2_font_helvR08_tr, GREY, 96, y + 13, detail);
}

static uint16_t pingCol(const PingResult &p, float goodMs, float okMs) {
  if (p.recv == 0 || p.loss() >= 5) return BAD;
  if (p.medMs <= goodMs && p.loss() == 0) return GOOD;
  return p.medMs <= okMs ? OK : BAD;
}

static void drawTests(Adafruit_GFX &g, U8G2_FOR_ADAFRUIT_GFX &u, int w, int h) {
  uint8_t s = tests.step;
  char right[32] = "";
  if (s == 5) snprintf(right, sizeof right, "DONE %lus AGO", (millis() - tests.finishedMs) / 1000);
  else if (s > 0) strcpy(right, "RUNNING...");
  else if (!connected()) strcpy(right, "NOT CONNECTED");
  header(g, u, w, "TESTS", right);

  int rowH = max(22, (h - 40) / 5), y = 24 + rowH - 6;
  char m[24], d[48];
  auto pingRow = [&](const char *label, int idx, const PingResult &p, float goodMs, float okMs) {
    if (p.recv) snprintf(m, sizeof m, "%.0f MS", p.medMs);
    else strcpy(m, "NO REPLY");
    snprintf(d, sizeof d, "JITTER %.0f  LOSS %.0f%%", p.jitterMs, p.loss());
    testRow(g, u, w, y, label, s == idx, s > idx, pingCol(p, goodMs, okMs), m, d);
    y += rowH;
  };
  pingRow("ROUTER", 1, tests.router, 5, 20);
  pingRow("INTERNET", 2, tests.internet, 30, 80);

  if (tests.dnsMs >= 0) snprintf(m, sizeof m, "%d MS", tests.dnsMs);
  else strcpy(m, "FAILED");
  snprintf(d, sizeof d, tests.dnsFails ? "%d FAILED" : "4 LOOKUPS", tests.dnsFails);
  uint16_t dc = tests.dnsMs < 0 || tests.dnsFails ? BAD : tests.dnsMs <= 50 ? GOOD : tests.dnsMs <= 150 ? OK : BAD;
  testRow(g, u, w, y, "DNS", s == 3, s > 3, dc, m, d);
  y += rowH;

  if (tests.mbps >= 0) snprintf(m, sizeof m, "%.1f MBPS", tests.mbps);
  else strcpy(m, "FAILED");
  uint16_t sc = tests.mbps < 0 ? BAD : tests.mbps >= 10 ? GOOD : tests.mbps >= 3 ? OK : BAD;
  testRow(g, u, w, y, "DOWNLOAD", s == 4, s > 4, sc, m, tests.error[0] ? tests.error : tests.source);
  if (s == 4 && tests.mbps >= 0) {  // live speed while downloading
    snprintf(d, sizeof d, "%.1f MBPS SO FAR", tests.mbps);
    textR(u, u8g2_font_helvR08_tr, GREY, w - 6, y, d);
  }
  y += rowH;

  if (s == 0 && connected()) text(u, u8g2_font_helvR08_tr, GREY, 18, y, "Starting...");
  if (s == 5) text(u, u8g2_font_helvR08_tr, GREY, 18, min(y, h - 8), "Leave and come back after 30 s to run again");
}

static bool pageDots = true;
void setPageDots(bool on) { pageDots = on; }

void draw(Page p, Adafruit_GFX &g, U8G2_FOR_ADAFRUIT_GFX &u, int w, int h, float timeLeft) {
  g.fillScreen(BLACK);
  u.begin(g);
  u.setFontMode(1);
  switch (p) {
    case CONNECTION: drawConnection(g, u, w, h); break;
    case NETWORKS: drawNetworks(g, u, w, h); break;
    case CHANNELS: drawChannels(g, u, w, h); break;
    case TESTS: drawTests(g, u, w, h); break;
    default: break;
  }
  // Page dots, bottom centre.
  for (int i = 0; i < PAGE_COUNT && pageDots; i++) {
    int x = w / 2 - (PAGE_COUNT - 1) * 5 + i * 10;
    if (i == p) g.fillCircle(x, h - 9, 2, WHITE);
    else g.drawCircle(x, h - 9, 2, DARK);
  }
  timeBar(g, w, h, timeLeft);
}

}  // namespace WifiDiag
