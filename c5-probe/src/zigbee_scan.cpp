#include "zigbee_scan.h"

#include <algorithm>
#include <esp_ieee802154.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace ZigbeeScan {

static constexpr int ED_SAMPLES = 4;
static constexpr uint32_t ED_SYMBOLS = 1250;  // 20 ms each (16 us symbols)
static constexpr uint32_t LISTEN_MS = 180;

static Channel chans[NCH];
static Pan pans[MAX_PANS];
static int panN = 0;
static volatile bool busy = false;
static volatile int curCh = 0;
static uint32_t lastDone = 0, scans = 0;
static char err[48] = "";
static TaskHandle_t task = nullptr;

// Sniffer state
static volatile bool sniffOn = false, sniffWanted = false;
static volatile bool focus = false;  // Zigbee mode: priority + continuous listening
static volatile int sniffCh = 0, sniffActiveCh = 0;
static uint32_t sniffUntil = 0, sniffCount = 0;
static float sniffFps = 0;
static Node nodes[MAX_NODES];
static int nodeN = 0;
static portMUX_TYPE nodeMux = portMUX_INITIALIZER_UNLOCKED;

// ------------------------------------------------------------------ ISR side
// Received frames are copied into a small ring and parsed in the scan task.
struct RxFrame {
  uint8_t len;
  uint8_t data[127];
  int8_t rssi;
  uint8_t lqi;
  uint8_t ch;
};
static constexpr int RING = 24;
static RxFrame ring[RING];
static volatile int ringHead = 0, ringTail = 0;
static volatile int8_t edResult = 0;
static volatile bool edDone = false, txDone = false;
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

static void IRAM_ATTR onRx(uint8_t *frame, esp_ieee802154_frame_info_t *info) {
  portENTER_CRITICAL_ISR(&mux);
  int next = (ringHead + 1) % RING;
  if (next != ringTail) {
    RxFrame &f = ring[ringHead];
    uint8_t len = frame[0];
    if (len > 127) len = 127;
    f.len = len;
    memcpy(f.data, frame + 1, len);
    f.rssi = info->rssi;
    f.lqi = info->lqi;
    f.ch = info->channel;
    ringHead = next;
  }
  portEXIT_CRITICAL_ISR(&mux);
  esp_ieee802154_receive_handle_done(frame);
}
static void IRAM_ATTR onEd(int8_t power) {
  edResult = power;
  edDone = true;
}
static void IRAM_ATTR onTxDone(const uint8_t *, const uint8_t *ack, esp_ieee802154_frame_info_t *) {
  if (ack) esp_ieee802154_receive_handle_done(ack);
  txDone = true;
}
static void IRAM_ATTR onTxFailed(const uint8_t *, esp_ieee802154_tx_error_t) { txDone = true; }

// ------------------------------------------------------------------ parsing
static Pan *panFor(uint16_t id, uint8_t ch) {
  for (int i = 0; i < panN; i++)
    if (pans[i].panId == id && pans[i].channel == ch) return &pans[i];
  if (panN >= MAX_PANS) return nullptr;
  Pan &p = pans[panN++];
  memset(&p, 0, sizeof p);
  p.panId = id;
  p.channel = ch;
  p.rssi = -128;
  return &p;
}

// Frame without the length byte; the last 2 bytes are RSSI/LQI (replacing the FCS).
static void parse(const RxFrame &f) {
  int len = f.len - 2;
  const uint8_t *d = f.data;
  if (len < 3) return;
  Channel &c = chans[f.ch - FIRST_CH];
  c.frames++;
  if (f.rssi > c.bestRssi) c.bestRssi = f.rssi;

  uint16_t fcf = d[0] | (d[1] << 8);
  uint8_t type = fcf & 7;
  bool panComp = fcf & (1 << 6);
  uint8_t dstMode = (fcf >> 10) & 3, srcMode = (fcf >> 14) & 3;
  uint8_t version = (fcf >> 12) & 3;
  if (type == 2 || version > 1) return;  // acks carry no PAN; skip 2015-format frames
  int p = 3;
  uint16_t panId = 0xFFFF;
  const uint8_t *src = nullptr;
  if (dstMode) {
    if (p + 2 > len) return;
    panId = d[p] | (d[p + 1] << 8);
    p += 2 + (dstMode == 2 ? 2 : 8);
  }
  if (srcMode) {
    if (!dstMode || !panComp) {
      if (p + 2 > len) return;
      panId = d[p] | (d[p + 1] << 8);
      p += 2;
    }
    src = d + p;
    p += srcMode == 2 ? 2 : 8;
  }
  if (p > len || panId == 0xFFFF) return;
  bool secured = fcf & (1 << 3);

  if (sniffOn && src) {  // live sniffer: who is talking
    uint32_t now = millis();
    bool ext = srcMode == 3;
    uint8_t a[8] = {};
    if (ext)
      for (int i = 0; i < 8; i++) a[i] = src[7 - i];
    else
      a[0] = src[1], a[1] = src[0];
    portENTER_CRITICAL(&nodeMux);
    int k = -1;
    for (int i = 0; i < nodeN; i++)
      if (nodes[i].pan == panId && nodes[i].ext == ext && memcmp(nodes[i].addr, a, 8) == 0) k = i;
    if (k < 0) {
      if (nodeN < MAX_NODES) k = nodeN++;
      else {
        k = 0;
        for (int i = 1; i < nodeN; i++)
          if (nodes[i].lastSeen < nodes[k].lastSeen) k = i;
      }
      memset(&nodes[k], 0, sizeof(Node));
      nodes[k].pan = panId;
      nodes[k].ext = ext;
      memcpy(nodes[k].addr, a, 8);
      nodes[k].firstSeen = now;
    }
    Node &nd = nodes[k];
    nd.frames++;
    if (type == 1) nd.data++;
    if (type == 3) nd.cmds++;
    if (type == 0) nd.beacons = true;
    if (secured) nd.secured = true;
    nd.rssi = f.rssi;
    nd.lqi = f.lqi;
    nd.lastSeen = now;
    portEXIT_CRITICAL(&nodeMux);
  }

  Pan *pan = panFor(panId, f.ch);
  if (!pan) return;
  pan->frames++;
  if (f.rssi > pan->rssi) {
    pan->rssi = f.rssi;
    pan->lqi = f.lqi;
  }
  if (secured) {  // Thread secures every MAC frame
    if (pan->kind == UNKNOWN) pan->kind = THREAD;
    return;
  }
  if (type != 0) return;  // the rest is for beacons only

  // Beacon: superframe spec (2), GTS (1+), pending addresses (1+), payload.
  if (p + 4 > len) return;
  uint16_t sf = d[p] | (d[p + 1] << 8);
  p += 2;
  uint8_t gts = d[p++] & 7;
  if (gts) p += 1 + 3 * gts;
  if (p >= len) return;
  uint8_t pend = d[p++];
  p += 2 * (pend & 7) + 8 * ((pend >> 4) & 7);
  pan->beacon = true;
  if (pan->beacons < 255) pan->beacons++;
  if (sf & (1 << 14)) pan->coordinator = true;
  if (sf & (1 << 15)) pan->permitJoin = true;
  if (p >= len) return;
  uint8_t proto = d[p];
  if (proto == 0x00 && p + 11 <= len) {  // Zigbee
    pan->kind = ZIGBEE;
    pan->stackProfile = d[p + 1] & 0x0F;
    if (d[p + 2] & (1 << 2)) pan->routerCapacity = true;
    for (int i = 0; i < 8; i++) pan->extPan[i] = d[p + 3 + 7 - i];  // shown MSB first
  } else if (proto == 0x03 && p + 26 <= len) {  // Thread
    pan->kind = THREAD;
    memcpy(pan->name, d + p + 2, 16);
    pan->name[16] = 0;
    for (int i = 0; i < 8; i++) pan->extPan[i] = d[p + 18 + i];
  }
}

static void drainRing() {
  while (true) {
    RxFrame f;
    portENTER_CRITICAL(&mux);
    bool any = ringTail != ringHead;
    if (any) {
      f = ring[ringTail];
      ringTail = (ringTail + 1) % RING;
    }
    portEXIT_CRITICAL(&mux);
    if (!any) break;
    if (f.ch >= FIRST_CH && f.ch <= LAST_CH) parse(f);
  }
}

// ------------------------------------------------------------------ the scan
static uint8_t seq = 0;

static bool waitFlag(volatile bool &flag, uint32_t ms) {
  uint32_t t0 = millis();
  while (!flag) {
    if (millis() - t0 > ms) return false;
    vTaskDelay(1);
  }
  return true;
}

static void sniffLoop() {
  ringHead = ringTail = 0;
  esp_ieee802154_set_promiscuous(true);
  esp_ieee802154_set_rx_when_idle(true);
  sniffOn = true;
  sniffActiveCh = 0;  // forces a retune below
  uint32_t winStart = millis(), winCount = 0;
  // Listen in bursts: continuous 802.15.4 receive starves Wi-Fi on the shared
  // radio (the probe dropped off the network). 400 ms on, 150 ms off.
  uint32_t burstAt = millis();
  bool listening = true;
  while (sniffWanted && (sniffUntil == 0 || (int32_t)(millis() - sniffUntil) < 0)) {
    uint32_t now = millis();
    if (focus && !listening) {  // Zigbee mode: no breaks for Wi-Fi
      esp_ieee802154_set_rx_when_idle(true);
      esp_ieee802154_receive();
      listening = true;
    } else if (!focus && listening && now - burstAt >= 400) {
      esp_ieee802154_set_rx_when_idle(false);
      esp_ieee802154_sleep();
      listening = false;
      burstAt = now;
    } else if (!listening && now - burstAt >= 150) {
      esp_ieee802154_set_rx_when_idle(true);
      esp_ieee802154_receive();
      listening = true;
      burstAt = now;
    }
    if (listening && sniffActiveCh != sniffCh) {
      sniffActiveCh = sniffCh;
      esp_ieee802154_set_channel(sniffActiveCh);
      esp_ieee802154_receive();
    }
    uint32_t before = chans[sniffActiveCh - FIRST_CH].frames;
    drainRing();
    uint32_t got = chans[sniffActiveCh - FIRST_CH].frames - before;
    sniffCount += got;
    winCount += got;
    if (millis() - winStart >= 2000) {
      sniffFps = winCount * 1000.0f / (millis() - winStart);
      winStart = millis();
      winCount = 0;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  sniffOn = false;
  sniffWanted = false;
  sniffActiveCh = 0;
  esp_ieee802154_set_rx_when_idle(false);
  esp_ieee802154_set_promiscuous(false);
  esp_ieee802154_sleep();  // never disable (see below)
  Serial.printf("# zigbee sniff: stopped, %lu frames, %d devices\n", (unsigned long)sniffCount, nodeN);
}

static void scanTask(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (sniffWanted) {
      sniffLoop();
      continue;
    }
    uint32_t t0 = millis();
    err[0] = 0;
    memset(chans, 0, sizeof chans);
    for (auto &c : chans) c.bestRssi = -128;
    panN = 0;
    ringHead = ringTail = 0;

    esp_ieee802154_set_promiscuous(true);
    esp_ieee802154_set_rx_when_idle(true);
    esp_ieee802154_set_txpower(10);

    for (int ch = FIRST_CH; ch <= LAST_CH; ch++) {
      curCh = ch;
      Channel &c = chans[ch - FIRST_CH];
      esp_ieee802154_set_channel(ch);

      int sum = 0, mx = -128, got = 0;
      for (int s = 0; s < ED_SAMPLES; s++) {
        edDone = false;
        if (esp_ieee802154_energy_detect(ED_SYMBOLS) != ESP_OK) continue;
        if (!waitFlag(edDone, 100)) continue;
        sum += edResult;
        mx = max(mx, (int)edResult);
        got++;
      }
      c.energyMax = got ? mx : -128;
      c.energyAvg = got ? sum / got : -128;

      // Beacon request: MAC command, dst short broadcast, no src, PAN 0xFFFF.
      uint8_t req[] = {10, 0x03, 0x08, seq++, 0xFF, 0xFF, 0xFF, 0xFF, 0x07, 0, 0};
      esp_ieee802154_receive();
      txDone = false;
      if (esp_ieee802154_transmit(req, false) == ESP_OK) waitFlag(txDone, 50);
      esp_ieee802154_receive();
      uint32_t until = millis() + LISTEN_MS;
      while ((int32_t)(until - millis()) > 0) {
        drainRing();
        vTaskDelay(pdMS_TO_TICKS(5));
      }
      drainRing();
    }
    // Back to sleep, but never esp_ieee802154_disable(): on the C5 (Arduino
    // 3.3 / IDF 5.5) disabling 802.15.4 while Wi-Fi runs leaves Wi-Fi deaf
    // (scans find nothing, the link drops) until a power cycle.
    esp_ieee802154_set_rx_when_idle(false);
    esp_ieee802154_set_promiscuous(false);
    esp_ieee802154_sleep();
    curCh = 0;

    // Beacons first, then strongest.
    std::sort(pans, pans + panN, [](const Pan &a, const Pan &b) {
      if (a.beacon != b.beacon) return a.beacon;
      return a.rssi > b.rssi;
    });
    lastDone = millis();
    scans++;
    busy = false;
    Serial.printf("# zigbee scan: %d PANs in %lu ms\n", panN, lastDone - t0);
    if (sniffWanted) sniffLoop();  // a sniff was asked for during the scan
  }
}

void begin() {
  if (task) return;
  esp_ieee802154_event_cb_list_t cbs = {};
  cbs.rx_done_cb = onRx;
  cbs.ed_done_cb = onEd;
  cbs.tx_done_cb = onTxDone;
  cbs.tx_failed_cb = onTxFailed;
  if (esp_ieee802154_event_callback_list_register(cbs) != ESP_OK) strlcpy(err, "callback register failed", sizeof err);
  for (auto &c : chans) {
    c.energyMax = c.energyAvg = -128;
    c.bestRssi = -128;
  }
  // Enabled once and kept (asleep) from then on. Enabling it also brings back
  // Wi-Fi on a board left deaf by an earlier disable (that survives resets).
  if (esp_ieee802154_enable() != ESP_OK) strlcpy(err, "802.15.4 radio failed to start", sizeof err);
#if CONFIG_ESP_COEX_SW_COEXIST_ENABLE || CONFIG_EXTERNAL_COEX_ENABLE
  // Wi-Fi first: 802.15.4 listening and receiving take the lowest radio priority.
  setFocus(false);
#endif
  esp_ieee802154_sleep();
  xTaskCreate(scanTask, "zbscan", 4096, nullptr, 3, &task);
}

void start() {
  if (sniffWanted) sniffStop();
  if (busy || !task) return;
  busy = true;
  curCh = FIRST_CH;
  xTaskNotifyGive(task);
}

bool running() { return busy; }
int progressChannel() { return curCh; }
uint32_t lastScanMs() { return lastDone; }
uint32_t scanCount() { return scans; }
const char *lastError() { return err; }
const Channel &channel(int ch) { return chans[constrain(ch, FIRST_CH, LAST_CH) - FIRST_CH]; }
int panCount() { return panN; }
const Pan &pan(int i) { return pans[i]; }

void setFocus(bool on) {
  static int applied = -1;
  focus = on;
  if (applied == (int)on) return;
  applied = on;
#if CONFIG_ESP_COEX_SW_COEXIST_ENABLE || CONFIG_EXTERNAL_COEX_ENABLE
  // Both / Wi-Fi mode: Wi-Fi first, 802.15.4 lowest. Zigbee mode: the reverse.
  esp_ieee802154_coex_config_t coex = on ? esp_ieee802154_coex_config_t{IEEE802154_HIGH, IEEE802154_HIGH, IEEE802154_HIGH}
                                         : esp_ieee802154_coex_config_t{IEEE802154_LOW, IEEE802154_LOW, IEEE802154_MIDDLE};
  esp_ieee802154_set_coex_config(coex);
#endif
}
bool focused() { return focus; }

void sniffStart(int ch, uint32_t seconds) {
  if (!task) return;
  ch = constrain(ch, FIRST_CH, LAST_CH);
  sniffCh = ch;
  sniffUntil = seconds ? millis() + seconds * 1000 : 0;
  if (sniffWanted) return;  // already running (or queued): just change channel / time
  portENTER_CRITICAL(&nodeMux);
  nodeN = 0;
  portEXIT_CRITICAL(&nodeMux);
  sniffCount = 0;
  sniffFps = 0;
  sniffWanted = true;
  if (!busy) xTaskNotifyGive(task);  // otherwise it starts when the running scan ends
  Serial.printf("# zigbee sniff: channel %d\n", ch);
}
void sniffStop() {
  sniffWanted = false;
  uint32_t t0 = millis();
  while (sniffOn && millis() - t0 < 200) delay(5);
}
bool sniffing() { return sniffWanted || sniffOn; }
int sniffChannel() { return sniffCh; }
uint32_t sniffFrames() { return sniffCount; }
float sniffRate() { return sniffFps; }
int nodeCount() { return nodeN; }
const Node &node(int i) { return nodes[i]; }

// 802.15.4 channel ch is centred on 2405 + 5*(ch-11) MHz, 2 MHz wide.
// Wi-Fi channel w is centred on 2407 + 5*w MHz, ~20 MHz wide (14 = 2484).
bool overlapsWifi(int ch, uint16_t wifiMask) {
  int fz = 2405 + 5 * (ch - FIRST_CH);
  for (int w = 1; w <= 14; w++) {
    if (!(wifiMask & (1 << w))) continue;
    int fw = w == 14 ? 2484 : 2407 + 5 * w;
    if (abs(fz - fw) < 11) return true;
  }
  return false;
}

int recommend(uint16_t wifiMask) {
  int best = 0;
  float bestScore = 1e9f;
  for (int ch = FIRST_CH; ch <= LAST_CH; ch++) {
    const Channel &c = channel(ch);
    if (c.energyAvg == -128) continue;
    float score = c.energyAvg + c.frames * 0.2f;
    for (int i = 0; i < panN; i++)
      if (pans[i].channel == ch) score += pans[i].beacon ? 8 : 4;  // someone else's network is here
    if (overlapsWifi(ch, wifiMask)) score += 30;
    if (ch == 15 || ch == 20 || ch == 25) score -= 3;  // well supported by every Zigbee stack
    if (ch == 26) score += 2;                            // some devices transmit at lower power on 26
    if (score < bestScore) {
      bestScore = score;
      best = ch;
    }
  }
  return best;
}

}  // namespace ZigbeeScan
