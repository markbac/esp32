// Split-flap railway departure board clock
// Waveshare ESP32-C6-Touch-LCD-1.47 (172x320 JD9853 IPS LCD, QMI8658 IMU).
//
// The screen is used in landscape (320x172):
//
//   [1][4]  :  [3][7]                         <- big hour/minute flaps
//   [M][O][N] [1][6] [N][O][V]      [4][2]    <- date and seconds flaps
//
// Tap for the energy page: electricity in use now, and today's electricity and gas.
// Tap again for the lights page: buttons for the office lights.
//
// Managed by ESP Fleet: settings, updates over Wi-Fi, and a code on the screen to add it.
//
// Press BOOT to invert the panel's colours if they come out wrong (remembered).
//
// Each character is a "flap" that, when it changes, steps through its
// character set one flip at a time like a real Solari board: the top half of
// the old card folds down over the hinge and reveals the next card.
//
// Time comes from NTP over Wi-Fi (UK time, GMT/BST). The IMU turns the picture
// the right way up if the board is rotated 180 degrees.

#include <Arduino.h>
#include <SPI.h>
#include <WiFi.h>
#include <Wire.h>
#include <time.h>

#include <EspFleet.h>
#include <HTTPClient.h>

#include "lights_page.h"
#include "meter_data.h"

#include <Adafruit_GFX.h>
#include <U8g2_for_Adafruit_GFX.h>

#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif

// ------------------------------------------------------------------ config
static const char *POSIX_TZ = "GMT0BST,M3.5.0/1,M10.5.0";  // UK
static const char *NTP_SERVER = "pool.ntp.org";

static constexpr uint32_t WIFI_RETRY_MS = 20000;
#ifndef METER_URL
#define METER_URL "http://192.168.1.10:8094/api/meter.json"  // example: set yours in secrets.h
#endif
#ifndef LIGHTS_URL
#define LIGHTS_URL "http://192.168.1.10:8101/api/lights"  // example: set yours in secrets.h
#endif
#ifndef METER_EVERY_MS
#define METER_EVERY_MS 30000
#endif
#ifndef METER_LOST_MS
#define METER_LOST_MS (5 * 60 * 1000)  // no reply for this long: every figure is old
#endif

// Settings, changed on ESP Fleet's page. The addresses need a restart, as other tasks read them.
static bool inverted = true;  // this panel shows colours inverted unless INVON is sent
static int backAfterS = 60;
static String meterUrl = METER_URL, lightsUrl = LIGHTS_URL;

static constexpr uint32_t FLIP_MS = 90;        // one half of a flip (fold or drop)
static constexpr uint32_t SPI_HZ = 40000000;

// Board pins (Waveshare docs).
static constexpr int PIN_LCD_SCK = 1, PIN_LCD_MOSI = 2, PIN_LCD_CS = 14, PIN_LCD_DC = 15,
                     PIN_LCD_RST = 22, PIN_LCD_BL = 23;
static constexpr int PIN_I2C_SDA = 18, PIN_I2C_SCL = 19;

// Panel: 172x320 portrait, visible columns start at 34 in the controller's RAM.
static constexpr int PANEL_W = 172, PANEL_H = 320, PANEL_X_OFFSET = 34;
// We draw in landscape.
static constexpr int SCR_W = 320, SCR_H = 172;

// ------------------------------------------------------------------ colours
static constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}
// White on black: near-black cards on a black background, white characters.
static const uint16_t COL_BG = rgb(0, 0, 0);
static const uint16_t COL_CARD_TOP = rgb(48, 48, 48);
static const uint16_t COL_CARD_BOT = rgb(36, 36, 36);
static const uint16_t COL_TEXT = rgb(255, 255, 255);
static const uint16_t COL_SECONDS = rgb(150, 150, 150);
static const uint16_t COL_HINGE = rgb(0, 0, 0);

// Darken an RGB565 colour by k/256.
static inline uint16_t shade(uint16_t c, uint16_t k) {
  uint16_t r = ((c >> 11) * k) >> 8, g = (((c >> 5) & 0x3F) * k) >> 8, b = ((c & 0x1F) * k) >> 8;
  return (r << 11) | (g << 5) | b;
}

// ------------------------------------------------------------------ JD9853 panel
// Init sequence from Waveshare's example (via the CircuitPython port):
// command, data length (0x80 = then a delay byte in ms), data...
static const uint8_t JD9853_INIT[] = {
    0x11, 0x80, 120,
    0xDF, 2, 0x98, 0x53,
    0xB2, 1, 0x23,
    0xB7, 4, 0x00, 0x47, 0x00, 0x6F,
    0xBB, 6, 0x1C, 0x1A, 0x55, 0x73, 0x63, 0xF0,
    0xC0, 2, 0x44, 0xA4,
    0xC1, 1, 0x16,
    0xC3, 8, 0x7D, 0x07, 0x14, 0x06, 0xCF, 0x71, 0x72, 0x77,
    0xC4, 12, 0x00, 0x00, 0xA0, 0x79, 0x0B, 0x0A, 0x16, 0x79, 0x0B, 0x0A, 0x16, 0x82,
    0xC8, 32, 0x3F, 0x32, 0x29, 0x29, 0x27, 0x2B, 0x27, 0x28, 0x28, 0x26, 0x25, 0x17, 0x12, 0x0D, 0x04, 0x00,
              0x3F, 0x32, 0x29, 0x29, 0x27, 0x2B, 0x27, 0x28, 0x28, 0x26, 0x25, 0x17, 0x12, 0x0D, 0x04, 0x00,
    0xD0, 5, 0x04, 0x06, 0x6B, 0x0F, 0x00,
    0xD7, 2, 0x00, 0x30,
    0xE6, 1, 0x14,
    0xDE, 1, 0x01,
    0xB7, 5, 0x03, 0x13, 0xEF, 0x35, 0x35,
    0xC1, 3, 0x14, 0x15, 0xC0,
    0xC2, 2, 0x06, 0x3A,
    0xC4, 2, 0x72, 0x12,
    0xBE, 1, 0x00,
    0xDE, 1, 0x02,
    0xE5, 3, 0x00, 0x02, 0x00,
    0xE5, 3, 0x01, 0x02, 0x00,
    0xDE, 1, 0x00,
    0x35, 1, 0x00,
    0x3A, 1, 0x05,  // 16-bit colour
    0xDE, 1, 0x02,
    0xE5, 3, 0x00, 0x02, 0x00,
    0xDE, 1, 0x00,
    0x36, 1, 0x00,  // MADCTL: native portrait; rotation is done in software
    0x29, 0,
};

static SPISettings spiSettings(SPI_HZ, MSBFIRST, SPI_MODE0);

static void lcdCommand(uint8_t cmd, const uint8_t *data = nullptr, size_t len = 0) {
  SPI.beginTransaction(spiSettings);
  digitalWrite(PIN_LCD_CS, LOW);
  digitalWrite(PIN_LCD_DC, LOW);
  SPI.write(cmd);
  if (len) {
    digitalWrite(PIN_LCD_DC, HIGH);
    SPI.writeBytes(data, len);
  }
  digitalWrite(PIN_LCD_CS, HIGH);
  SPI.endTransaction();
}

static void lcdInit() {
  pinMode(PIN_LCD_CS, OUTPUT);
  pinMode(PIN_LCD_DC, OUTPUT);
  pinMode(PIN_LCD_RST, OUTPUT);
  digitalWrite(PIN_LCD_CS, HIGH);
  SPI.begin(PIN_LCD_SCK, -1, PIN_LCD_MOSI, PIN_LCD_CS);

  digitalWrite(PIN_LCD_RST, HIGH);
  delay(10);
  digitalWrite(PIN_LCD_RST, LOW);
  delay(10);
  digitalWrite(PIN_LCD_RST, HIGH);
  delay(120);

  for (size_t i = 0; i < sizeof JD9853_INIT;) {
    uint8_t cmd = JD9853_INIT[i++];
    uint8_t n = JD9853_INIT[i++];
    bool hasDelay = n & 0x80;
    n &= 0x7F;
    lcdCommand(cmd, &JD9853_INIT[i], n);
    i += n;
    if (hasDelay) delay(JD9853_INIT[i++]);
  }

  ledcAttach(PIN_LCD_BL, 5000, 8);
  ledcWrite(PIN_LCD_BL, 220);
}

// Landscape frame buffer (110 KB). Pushed to the portrait panel rotated 90 degrees.
static GFXcanvas16 frame(SCR_W, SCR_H);
static U8G2_FOR_ADAFRUIT_GFX u8f;
static bool upsideDown = false;
static uint16_t lineBuf[PANEL_W];

// Send landscape columns x0..x1 of the frame (panel rows) to the display.
static void pushFrame(int x0 = 0, int x1 = SCR_W - 1) {
  if (x0 > x1) return;
  const uint16_t *fb = frame.getBuffer();
  // Landscape x maps to a panel row, landscape y to a panel column.
  int py0 = upsideDown ? (SCR_W - 1 - x1) : x0;
  int py1 = upsideDown ? (SCR_W - 1 - x0) : x1;
  uint8_t caset[4] = {0, PANEL_X_OFFSET, 0, PANEL_X_OFFSET + PANEL_W - 1};
  uint8_t raset[4] = {(uint8_t)(py0 >> 8), (uint8_t)py0, (uint8_t)(py1 >> 8), (uint8_t)py1};
  lcdCommand(0x2A, caset, 4);
  lcdCommand(0x2B, raset, 4);

  SPI.beginTransaction(spiSettings);
  digitalWrite(PIN_LCD_CS, LOW);
  digitalWrite(PIN_LCD_DC, LOW);
  SPI.write(0x2C);
  digitalWrite(PIN_LCD_DC, HIGH);
  for (int py = py0; py <= py1; py++) {
    for (int px = 0; px < PANEL_W; px++) {
      int x = upsideDown ? (SCR_W - 1 - py) : py;
      int y = upsideDown ? px : (SCR_H - 1 - px);
      uint16_t c = fb[y * SCR_W + x];
      lineBuf[px] = (c >> 8) | (c << 8);  // panel wants big-endian
    }
    SPI.writeBytes((uint8_t *)lineBuf, sizeof lineBuf);
  }
  digitalWrite(PIN_LCD_CS, HIGH);
  SPI.endTransaction();
}

// ------------------------------------------------------------------ flaps
static constexpr int BIG_W = 66, BIG_H = 100;
static constexpr int SMALL_W = 23, SMALL_H = 36;
static constexpr int SEC_W = 18, SEC_H = 28;

// Two scratch cards big enough for the largest flap.
static GFXcanvas16 cardA(BIG_W, BIG_H), cardB(BIG_W, BIG_H);

struct Flap {
  int x, y, w, h;
  const uint8_t *font;
  const char *charset;  // order the flaps are stacked in
  char shown;           // card currently fully visible
  char target;          // where we're heading
  char next;            // card being flipped to (one step on from shown)
  uint32_t flipStart;   // 0 = not flipping
  bool dirty;
  uint16_t textCol = COL_TEXT;
};

static void renderCard(GFXcanvas16 &c, const Flap &f, char ch) {
  // Card body with a slightly lighter top half, rounded corners, then the glyph.
  // The tile is inset by 1 px so a black gap frames every card.
  c.fillScreen(COL_BG);
  int r = f.h > 50 ? 6 : 3;
  int iw = f.w - 2, ih = f.h - 2;
  c.fillRoundRect(1, 1, iw, ih, r, COL_CARD_BOT);
  c.fillRoundRect(1, 1, iw, f.h / 2 - 1 + r, r, COL_CARD_TOP);
  c.fillRect(1, f.h / 2, iw, r, COL_CARD_BOT);

  u8f.begin(c);
  u8f.setFont(f.font);
  u8f.setFontMode(1);
  u8f.setForegroundColor(f.textCol);
  char s[2] = {ch, 0};
  int tw = u8f.getUTF8Width(s);
  int asc = u8f.getFontAscent();
  u8f.setCursor((f.w - tw) / 2, (f.h + asc) / 2);
  if (ch != ' ') u8f.print(s);

  // Hinge: a dark split across the middle with small notches at the sides.
  c.drawFastHLine(0, f.h / 2, f.w, COL_HINGE);
  if (f.h > 50) {
    c.drawFastHLine(0, f.h / 2 - 1, f.w, shade(COL_HINGE, 0));
    c.fillRect(0, f.h / 2 - 3, 2, 7, COL_BG);
    c.fillRect(f.w - 2, f.h / 2 - 3, 2, 7, COL_BG);
  }
}

static char stepAfter(const Flap &f, char ch) {
  const char *p = strchr(f.charset, ch);
  if (!p || !p[1]) return f.charset[0];
  return p[1];
}

// Copy rows [sy0, sy0+sh) of card `src` squashed into frame rows [dy0, dy0+dh), shaded.
static void blitRows(const GFXcanvas16 &src, const Flap &f, int sy0, int sh, int dy0, int dh, uint16_t k) {
  const uint16_t *s = const_cast<GFXcanvas16 &>(src).getBuffer();
  uint16_t *d = frame.getBuffer();
  for (int i = 0; i < dh; i++) {
    int sy = sy0 + (i * sh) / dh;
    const uint16_t *srow = s + sy * BIG_W;
    uint16_t *drow = d + (f.y + dy0 + i) * SCR_W + f.x;
    for (int x = 0; x < f.w; x++) drow[x] = k >= 256 ? srow[x] : shade(srow[x], k);
  }
}

// Draw a flap into the frame. During a flip, t runs 0..1.
static void drawFlap(Flap &f, float t) {
  int half = f.h / 2;
  if (t <= 0.0f || f.flipStart == 0) {
    renderCard(cardA, f, f.shown);
    blitRows(cardA, f, 0, f.h, 0, f.h, 256);
    return;
  }
  renderCard(cardA, f, f.shown);  // old
  renderCard(cardB, f, f.next);   // new
  // Static parts: new card's top half above the hinge, old card's bottom half below.
  blitRows(cardB, f, 0, half, 0, half, 256);
  blitRows(cardA, f, half, f.h - half, half, f.h - half, 256);
  if (t < 0.5f) {
    // Old top half folds down towards the hinge, darkening as it tilts away.
    float p = t / 0.5f;
    int ah = (int)(half * cosf(p * (float)M_PI / 2));
    if (ah > 0) blitRows(cardA, f, 0, half, half - ah, ah, 256 - (int)(120 * p));
  } else {
    // New bottom half falls from the hinge, brightening as it lands.
    float p = (t - 0.5f) / 0.5f;
    int ah = (int)((f.h - half) * sinf(p * (float)M_PI / 2));
    if (ah > 0) blitRows(cardB, f, half, f.h - half, half, ah, 136 + (int)(120 * p));
  }
}

static const char DIGITS[] = "0123456789";
static const char POWER_DIGITS[] = " 0123456789";
static const char ALNUM[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

// Layout (landscape 320x172).
static Flap flaps[] = {
    // Big HH MM
    {10, 12, BIG_W, BIG_H, u8g2_font_logisoso78_tn, DIGITS, '0', '0', '0', 0, true},
    {82, 12, BIG_W, BIG_H, u8g2_font_logisoso78_tn, DIGITS, '0', '0', '0', 0, true},
    {174, 12, BIG_W, BIG_H, u8g2_font_logisoso78_tn, DIGITS, '0', '0', '0', 0, true},
    {246, 12, BIG_W, BIG_H, u8g2_font_logisoso78_tn, DIGITS, '0', '0', '0', 0, true},
    // Seconds, bottom right: smaller, dimmer and set apart so "NOV 54" doesn't read as a year.
    {279, 134, SEC_W, SEC_H, u8g2_font_logisoso16_tn, DIGITS, '0', '0', '0', 0, true, COL_SECONDS},
    {298, 134, SEC_W, SEC_H, u8g2_font_logisoso16_tn, DIGITS, '0', '0', '0', 0, true, COL_SECONDS},
    // Date "MON 16 NOV", bottom left
    {6, 126, SMALL_W, SMALL_H, u8g2_font_logisoso22_tr, ALNUM, ' ', ' ', ' ', 0, true},
    {31, 126, SMALL_W, SMALL_H, u8g2_font_logisoso22_tr, ALNUM, ' ', ' ', ' ', 0, true},
    {56, 126, SMALL_W, SMALL_H, u8g2_font_logisoso22_tr, ALNUM, ' ', ' ', ' ', 0, true},
    {81, 126, SMALL_W, SMALL_H, u8g2_font_logisoso22_tr, ALNUM, ' ', ' ', ' ', 0, true},
    {106, 126, SMALL_W, SMALL_H, u8g2_font_logisoso22_tr, ALNUM, ' ', ' ', ' ', 0, true},
    {131, 126, SMALL_W, SMALL_H, u8g2_font_logisoso22_tr, ALNUM, ' ', ' ', ' ', 0, true},
    {156, 126, SMALL_W, SMALL_H, u8g2_font_logisoso22_tr, ALNUM, ' ', ' ', ' ', 0, true},
    {181, 126, SMALL_W, SMALL_H, u8g2_font_logisoso22_tr, ALNUM, ' ', ' ', ' ', 0, true},
    {206, 126, SMALL_W, SMALL_H, u8g2_font_logisoso22_tr, ALNUM, ' ', ' ', ' ', 0, true},
    {231, 126, SMALL_W, SMALL_H, u8g2_font_logisoso22_tr, ALNUM, ' ', ' ', ' ', 0, true},
};
static constexpr int NUM_FLAPS = sizeof flaps / sizeof flaps[0];
static constexpr int DATE_FIRST = 6, DATE_LEN = 10;

static void setTargets(const char *hhmm, const char *ss, const char *date) {
  for (int i = 0; i < 4; i++) flaps[i].target = hhmm[i];
  flaps[4].target = ss[0];
  flaps[5].target = ss[1];
  for (int i = 0; i < DATE_LEN; i++) flaps[DATE_FIRST + i].target = date[i] ? date[i] : ' ';
}

// Advance animations; returns the dirty x-range in *x0..*x1.
template <size_t N>
static void updateFlaps(Flap (&set)[N], uint32_t now, int *x0, int *x1) {
  for (auto &f : set) {
    if (f.flipStart == 0 && f.shown != f.target) {
      f.next = stepAfter(f, f.shown);
      f.flipStart = now ? now : 1;
    }
    if (f.flipStart) {
      float t = (now - f.flipStart) / (2.0f * FLIP_MS);
      if (t >= 1.0f) {
        f.shown = f.next;
        f.flipStart = 0;
        t = 0;
      }
      drawFlap(f, t);
      f.dirty = true;
    } else if (f.dirty) {
      drawFlap(f, 0);
    }
    if (f.dirty) {
      *x0 = min(*x0, f.x);
      *x1 = max(*x1, f.x + f.w - 1);
      if (!f.flipStart) f.dirty = false;
    }
  }
}

// ------------------------------------------------------------------ static decoration
static void drawStatic() {
  frame.fillScreen(COL_BG);
  // Colon between hours and minutes, centred on the big flaps.
  frame.fillRoundRect(153, 40, 10, 10, 2, COL_TEXT);
  frame.fillRoundRect(153, 74, 10, 10, 2, COL_TEXT);
  for (auto &f : flaps) f.dirty = true;
}

static bool timeValid() { return time(nullptr) > 1700000000; }

// ------------------------------------------------------------------ energy page
// Wattson is asked every half minute by a task of its own, so a slow reply never
// holds up the flaps.
static SemaphoreHandle_t meterLock;
static MeterData meterShared;
static uint32_t meterReplyMs = 0;  // millis() of the last good reply
static volatile int meterStatus = 0;  // last HTTP result; 200 = fine, 0 = not asked yet

static void meterTask(void *) {
  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      vTaskDelay(pdMS_TO_TICKS(1000));
      continue;
    }
    MeterData d;
    int code;
    {
      HTTPClient http;
      http.setConnectTimeout(4000);
      http.setTimeout(4000);
      code = http.begin(meterUrl) ? http.GET() : -1;
      if (code == 200 && !meterParse(http.getString().c_str(), d)) code = -2;
      http.end();
    }
    if (code == 200) {
      xSemaphoreTake(meterLock, portMAX_DELAY);
      meterShared = d;
      meterReplyMs = millis();
      xSemaphoreGive(meterLock);
    }
    if (code != meterStatus) Serial.printf("# meter status %d\n", code);
    meterStatus = code;
    vTaskDelay(pdMS_TO_TICKS(METER_EVERY_MS));
  }
}

static constexpr int PWR_W = 48, PWR_H = 70, PWR_Y = 22;
static Flap powerFlaps[] = {
    {8, PWR_Y, PWR_W, PWR_H, u8g2_font_logisoso50_tn, POWER_DIGITS, ' ', ' ', ' ', 0, true},
    {58, PWR_Y, PWR_W, PWR_H, u8g2_font_logisoso50_tn, POWER_DIGITS, ' ', ' ', ' ', 0, true},
    {108, PWR_Y, PWR_W, PWR_H, u8g2_font_logisoso50_tn, POWER_DIGITS, ' ', ' ', ' ', 0, true},
    {158, PWR_Y, PWR_W, PWR_H, u8g2_font_logisoso50_tn, POWER_DIGITS, ' ', ' ', ' ', 0, true},
    {208, PWR_Y, PWR_W, PWR_H, u8g2_font_logisoso50_tn, POWER_DIGITS, ' ', ' ', ' ', 0, true},
};
static const uint16_t COL_LABEL = rgb(150, 150, 150), COL_OLD = rgb(95, 95, 95);
static const uint16_t COL_LEVEL[] = {rgb(60, 200, 90), rgb(255, 170, 0), rgb(255, 60, 50)};

static void textAt(int x, int y, const uint8_t *font, uint16_t col, const char *s, bool right = false) {
  u8f.begin(frame);
  u8f.setFont(font);
  u8f.setFontMode(1);
  u8f.setForegroundColor(col);
  u8f.setCursor(right ? x - u8f.getUTF8Width(s) : x, y);
  u8f.print(s);
}

// Redraw what isn't a flap, if it changed. True if the whole frame needs sending.
static bool drawEnergy(bool force) {
  xSemaphoreTake(meterLock, portMAX_DELAY);
  MeterData d = meterShared;
  uint32_t replyMs = meterReplyMs;
  xSemaphoreGive(meterLock);
  uint32_t now = time(nullptr);
  time_t t = now;
  struct tm tmv;
  localtime_r(&t, &tmv);
  tmv.tm_hour = tmv.tm_min = tmv.tm_sec = 0;
  tmv.tm_isdst = -1;
  if (timeValid()) meterDropYesterday(d, mktime(&tmv));

  bool oldW = meterOld(d.wattsAt, now, WATTS_OLD_S), oldE = meterOld(d.elecAt, now, ELEC_OLD_S),
       oldG = meterOld(d.gasAt, now, GAS_OLD_S);
  // This works even before the clock has the time.
  bool lost = millis() - replyMs > METER_LOST_MS;
  if (lost) oldW = oldE = oldG = true;
  char w[6], ek[24], ec[24], gk[24], gc[24], status[32] = "";
  wattsText(d.watts, w);
  kwhText(d.elecKwh, ek, sizeof ek);
  costText(d.elecGbp, d.costEstimated, ec, sizeof ec);
  kwhText(d.gasKwh, gk, sizeof gk);
  costText(d.gasGbp, false, gc, sizeof gc);
  if (d.wattsAt == 0) strcpy(status, meterStatus == 0 || meterStatus == 200 ? "Waiting for data" : "No answer");
  else if (lost) strcpy(status, "No answer");
  else if (oldW) ageText(d.wattsAt, now, status, sizeof status);

  char sig[180];
  snprintf(sig, sizeof sig, "%s|%s|%s|%s|%s|%s|%d%d%d", w, ek, ec, gk, gc, status, oldW, oldE, oldG);
  static char lastSig[180];
  if (!force && !strcmp(sig, lastSig)) return false;
  strcpy(lastSig, sig);

  for (int i = 0; i < 5; i++) {
    powerFlaps[i].target = w[i];
    powerFlaps[i].textCol = oldW ? COL_OLD : COL_TEXT;
    powerFlaps[i].dirty = true;
  }
  frame.fillScreen(COL_BG);
  textAt(8, 15, u8g2_font_helvB10_tf, COL_LABEL, "ELECTRICITY NOW");
  textAt(SCR_W - 8, 15, u8g2_font_helvB10_tf, COL_LEVEL[POWER_MEDIUM], status, true);
  textAt(266, PWR_Y + 60, u8g2_font_logisoso38_tr, oldW ? COL_OLD : COL_TEXT, "W");

  static constexpr int BAR_X = 8, BAR_Y = 98, BAR_W = SCR_W - 16, BAR_H = 8;
  frame.fillRoundRect(BAR_X, BAR_Y, BAR_W, BAR_H, 3, COL_CARD_BOT);
  int fill = barPixels(d.watts, BAR_W);
  if (fill > 0) frame.fillRoundRect(BAR_X, BAR_Y, max(fill, 6), BAR_H, 3, oldW ? COL_OLD : COL_LEVEL[powerLevel(d.watts)]);

  static constexpr int MID = 164;
  uint16_t ce = oldE ? COL_OLD : COL_TEXT, cg = oldG ? COL_OLD : COL_TEXT;
  textAt(8, 122, u8g2_font_helvB10_tf, COL_LABEL, "ELEC TODAY");
  textAt(MID + 8, 122, u8g2_font_helvB10_tf, COL_LABEL, "GAS TODAY");
  textAt(8, 144, u8g2_font_helvB18_tf, ce, ec);
  textAt(MID + 8, 144, u8g2_font_helvB18_tf, cg, gc);
  textAt(8, 165, u8g2_font_helvB14_tf, ce, ek);
  textAt(MID + 8, 165, u8g2_font_helvB14_tf, cg, gk);
  frame.drawFastVLine(MID - 4, 112, 54, COL_CARD_TOP);
  return true;
}

// ------------------------------------------------------------------ lights page
// LumaBoard passes changes on to Home Assistant, and only for the lights on its own list.
static SemaphoreHandle_t lightsLock;
static LightState lights[NUM_LIGHTS];
static volatile uint32_t lightsReplyMs = 0;  // millis() of the last good reply, 0 = none yet
static volatile bool lightsOpen = false;
struct LightCmd {
  int8_t light;  // -1 = just look
  bool on;
};
static QueueHandle_t lightCmds;

static void lightsTask(void *) {
  for (;;) {
    LightCmd cmd;
    // Look every 3 s while the page is open; otherwise sleep until something is asked for.
    bool asked = xQueueReceive(lightCmds, &cmd, lightsOpen ? pdMS_TO_TICKS(3000) : portMAX_DELAY);
    if (asked && cmd.light >= 0) {
      HTTPClient http;
      http.setConnectTimeout(3000);
      http.setTimeout(6000);
      char body[96];
      snprintf(body, sizeof body, "{\"entity\":\"%s\",\"on\":%s}", LIGHTS[cmd.light].id, cmd.on ? "true" : "false");
      int code = -1;
      if (http.begin(lightsUrl + "/set")) {
        http.addHeader("Content-Type", "application/json");
        code = http.POST(body);
      }
      // A refusal by Home Assistant comes back as 200 with "ok": false.
      bool ok = false;
      if (code == 200) {
        JsonDocument doc;
        ok = !deserializeJson(doc, http.getString()) && (doc["ok"] | false);
      }
      http.end();
      Serial.printf("# light %d %s: %s (%d)\n", cmd.light, cmd.on ? "on" : "off", ok ? "done" : "refused", code);
      if (!ok) {
        xSemaphoreTake(lightsLock, portMAX_DELAY);
        lights[cmd.light].refused();
        xSemaphoreGive(lightsLock);
      }
      if (uxQueueMessagesWaiting(lightCmds)) continue;
    }
    if (!lightsOpen) continue;
    HTTPClient http;
    http.setConnectTimeout(3000);
    http.setTimeout(6000);
    if (http.begin(lightsUrl) && http.GET() == 200) {
      String s = http.getString();
      xSemaphoreTake(lightsLock, portMAX_DELAY);
      if (lightsParse(s.c_str(), lights, millis())) lightsReplyMs = millis() | 1;
      xSemaphoreGive(lightsLock);
    }
    http.end();
  }
}

static void lightAsk(int i, bool on) {
  LightCmd cmd = {(int8_t)i, on};
  if (xQueueSend(lightCmds, &cmd, 0) != pdTRUE) return;
  if (i < 0) return;
  xSemaphoreTake(lightsLock, portMAX_DELAY);
  lights[i].ask(on, millis());
  xSemaphoreGive(lightsLock);
}

// Returns true if the tap means "leave the page".
static bool lightsTap(int x, int y) {
  int hit = lightsHit(x, y, NUM_LIGHTS);
  if (hit == HIT_EXIT) return true;
  LightState now[NUM_LIGHTS];
  xSemaphoreTake(lightsLock, portMAX_DELAY);
  memcpy(now, lights, sizeof now);
  xSemaphoreGive(lightsLock);
  for (int i = 0; i < NUM_LIGHTS; i++) {
    if (!now[i].known) continue;
    if (hit == i) lightAsk(i, !now[i].on);
    if (hit == HIT_ALL_OFF && now[i].on) lightAsk(i, false);
  }
  return false;
}

static void textMid(const Rect &r, int y, const uint8_t *font, uint16_t col, const char *s) {
  u8f.begin(frame);
  u8f.setFont(font);
  textAt(r.x + (r.w - u8f.getUTF8Width(s)) / 2, y, font, col, s);
}

static bool drawLights(bool force) {
  LightState now[NUM_LIGHTS];
  xSemaphoreTake(lightsLock, portMAX_DELAY);
  memcpy(now, lights, sizeof now);
  xSemaphoreGive(lightsLock);
  uint32_t reply = lightsReplyMs;
  bool lost = !reply || millis() - reply > 15000;
  char sig[NUM_LIGHTS + 2] = {};
  bool anyOn = false;
  for (int i = 0; i < NUM_LIGHTS; i++) {
    bool ok = now[i].known && !lost;
    sig[i] = !ok ? '?' : now[i].on ? '1' : '0';
    anyOn |= ok && now[i].on;
  }
  sig[NUM_LIGHTS] = lost ? 'x' : '-';
  static char lastSig[NUM_LIGHTS + 2];
  if (!force && !strcmp(sig, lastSig)) return false;
  strcpy(lastSig, sig);

  frame.fillScreen(COL_BG);
  textAt(8, 18, u8g2_font_helvB12_tf, COL_LABEL, "OFFICE LIGHTS");
  textAt(SCR_W - 8, 18, u8g2_font_helvB12_tf, COL_TEXT, "CLOCK >", true);
  static const uint16_t COL_LIT = rgb(255, 180, 40);
  for (int i = 0; i < NUM_LIGHTS; i++) {
    Rect r = lightRect(i, NUM_LIGHTS);
    bool ok = sig[i] != '?', on = sig[i] == '1';
    frame.fillRoundRect(r.x, r.y, r.w, r.h, 8, on ? COL_LIT : COL_CARD_BOT);
    uint16_t col = on ? COL_BG : ok ? COL_TEXT : COL_OLD;
    bool tall = r.h > 60, two = LIGHTS[i].line2[0];
    const uint8_t *font = tall ? u8g2_font_helvB14_tf : u8g2_font_helvB10_tf;
    int step = tall ? 20 : 13, y = r.y + (tall ? (two ? 28 : 38) : (two ? 15 : 20));
    textMid(r, y, font, col, LIGHTS[i].line1);
    if (two) textMid(r, y + step, font, col, LIGHTS[i].line2);
    textMid(r, r.y + r.h - (tall ? 14 : 5), tall ? u8g2_font_helvB18_tf : font, col, !ok ? "--" : on ? "ON" : "OFF");
  }
  frame.fillRoundRect(ALL_OFF.x, ALL_OFF.y, ALL_OFF.w, ALL_OFF.h, 8, COL_CARD_TOP);
  textMid(ALL_OFF, ALL_OFF.y + 24, u8g2_font_helvB14_tf, anyOn ? COL_TEXT : COL_OLD, lost ? "NO ANSWER" : "ALL OFF");
  return true;
}

// ------------------------------------------------------------------ colour inversion (BOOT button)
static constexpr int PIN_BOOT = 9;

static void applyInversion() { lcdCommand(inverted ? 0x21 : 0x20); }

// ------------------------------------------------------------------ IMU (orientation)
static uint8_t imuAddr = 0;

static bool imuInit() {
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
  for (uint8_t a : {0x6B, 0x6A}) {
    Wire.beginTransmission(a);
    Wire.write(0x00);
    if (Wire.endTransmission(false) == 0 && Wire.requestFrom(a, (uint8_t)1) == 1 && Wire.read() == 0x05) {
      imuAddr = a;
      break;
    }
  }
  if (!imuAddr) return false;
  auto w = [](uint8_t reg, uint8_t v) {
    Wire.beginTransmission(imuAddr);
    Wire.write(reg);
    Wire.write(v);
    Wire.endTransmission();
  };
  w(0x02, 0x40);  // auto-increment
  w(0x03, 0x26);  // accel +-8 g
  w(0x08, 0x01);  // accel only
  return true;
}

// Returns acceleration (g) along the IMU axes, or false.
static bool imuAccel(float &ax, float &ay, float &az) {
  if (!imuAddr) return false;
  Wire.beginTransmission(imuAddr);
  Wire.write(0x35);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(imuAddr, (uint8_t)6) != 6) return false;
  int16_t v[3];
  for (auto &x : v) x = Wire.read() | (Wire.read() << 8);
  ax = v[0] / 4096.0f;
  ay = v[1] / 4096.0f;
  az = v[2] / 4096.0f;
  return true;
}

// ------------------------------------------------------------------ touch (tap anywhere)
// AXS5106L touch controller at I2C 0x63. We only need "was the screen tapped", so we
// watch its interrupt line, which goes low while a finger is down.
static constexpr int PIN_TP_RST = 20, PIN_TP_INT = 21;
static constexpr uint8_t TP_ADDR = 0x63;

// The INT line is caught by an interrupt so even a short pulse is never missed.
static volatile uint32_t tpEdgeUs = 0;  // micros() of the latest falling edge
static void IRAM_ATTR onTouchInt() { tpEdgeUs = micros() | 1; }

static void touchInit() {
  pinMode(PIN_TP_INT, INPUT_PULLUP);
  pinMode(PIN_TP_RST, OUTPUT);
  // Reset timing from Waveshare's driver: 200 ms low, then 300 ms to boot.
  digitalWrite(PIN_TP_RST, LOW);
  delay(200);
  digitalWrite(PIN_TP_RST, HIGH);
  delay(300);
  attachInterrupt(PIN_TP_INT, onTouchInt, FALLING);
}

// Touch report from register 0x01: [gesture, points, xh, xl, yh, yl, ...], 12-bit
// coordinates in the panel's native portrait frame (x 0..171, y 0..319).
// The chip ignores a repeated start: the register address goes in its own transfer
// (with a stop), then at least 45 us before reading the 14-byte report.
static bool touchRead(int *px, int *py) {
  uint8_t d[14] = {};
  Wire.beginTransmission(TP_ADDR);
  Wire.write(0x01);
  if (Wire.endTransmission(true) != 0) {
    Serial.println("# touch: no ack");
    return false;
  }
  delayMicroseconds(100);
  if (Wire.requestFrom(TP_ADDR, (uint8_t)sizeof d) != sizeof d) {
    Serial.println("# touch: short read");
    return false;
  }
  for (auto &b : d) b = Wire.read();
  Serial.printf("# touch raw %02X %02X %02X %02X %02X %02X\n", d[0], d[1], d[2], d[3], d[4], d[5]);
  if ((d[1] & 0x0F) == 0) return false;
  *px = ((d[2] & 0x0F) << 8) | d[3];
  *py = ((d[4] & 0x0F) << 8) | d[5];
  return true;
}

// True once per tap, with a lockout so one touch (which can pulse INT several
// times) counts once. *edgeUs gets when the finger landed, for latency logging.
// *screenX and *screenY get where it was in the picture, or -1 if unknown.
// The controller's x runs the opposite way to the panel's columns.
static bool tapped(uint32_t now, uint32_t *edgeUs, int *screenX, int *screenY) {
  static uint32_t lastTap = 0;
  uint32_t e = tpEdgeUs;
  if (!e) return false;
  tpEdgeUs = 0;
  // Reading the report also makes the controller release its interrupt.
  int px, py;
  bool havePos = touchRead(&px, &py);
  if (now - lastTap < 400) return false;
  lastTap = now;
  *edgeUs = e;
  // Landscape x runs along the panel's long (y) axis, reversed when upside down.
  *screenX = havePos ? (upsideDown ? SCR_W - 1 - py : py) : -1;
  *screenY = havePos ? (upsideDown ? SCR_H - 1 - px : px) : -1;
  if (havePos) Serial.printf("# touch panel x %d y %d -> screen %d,%d\n", px, py, *screenX, *screenY);
  return true;
}

// ------------------------------------------------------------------ pages
// A tap goes clock -> energy -> lights. On the lights page the top strip goes back to the
// clock. A minute without a touch goes back to the clock from either page, which also means
// a stray tap later can't switch a light.
// Until ESP Fleet knows the clock, its code takes turns with the clock, 10 s each.
enum Page { PAGE_CLOCK, PAGE_ENERGY, PAGE_LIGHTS, PAGE_CODE };
static constexpr uint32_t CODE_TURN_MS = 10000;

// ------------------------------------------------------------------ ESP Fleet
static char joinCode[12] = "";

static void message(const char *title, const char *big, const char *small) {
  frame.fillScreen(COL_BG);
  Rect all = {0, 0, SCR_W, SCR_H};
  textMid(all, 40, u8g2_font_helvB14_tf, COL_LABEL, title);
  textMid(all, 102, u8g2_font_helvB24_tf, COL_TEXT, big);
  textMid(all, 150, u8g2_font_helvB10_tf, COL_LABEL, small);
  pushFrame();
}

static const FleetConfig fleet = {
    nullptr, nullptr, "C6 clock", ESPFLEET_MARKER("c6-flap-clock", "1.1.0"),
    [](int percent) { message("UPDATING", (String(percent) + "%").c_str(), "Leave it plugged in"); },
    [](const char *title, const char *text) {
      message(title, "", text);
      delay(2500);  // long enough to read
    },
    [](const char *code) { strlcpy(joinCode, code ? code : "", sizeof joinCode); }, "flap-clock"};

static void fleetSettings() {
  fleet_int({.key = "back", .title = "Back to the clock after", .unit = "s", .group = "Screen", .help = "How long the other pages stay without a touch."}, &backAfterS, 10, 600, 10);
  fleet_bool({.key = "invert", .title = "Invert the panel", .group = "Screen", .help = "Change this if the colours look like a negative. The BOOT button does the same.", .changed = applyInversion}, &inverted);
  fleet_text({.key = "meter", .title = "Energy figures from", .group = "Servers", .restart = true, .locked = true}, &meterUrl, 100, true);
  fleet_text({.key = "lights", .title = "Lights from", .group = "Servers", .restart = true, .locked = true}, &lightsUrl, 100, true);
  fleet_status([](JsonObject s) {
    s["clock_set"] = timeValid();
    s["upside_down"] = upsideDown;
    s["energy_answer"] = meterStatus == 200;
  });
}

// ------------------------------------------------------------------ main
void setup() {
  Serial.begin(115200);
  // USB serial writes block when no PC program has the port open, which froze the
  // animation for seconds at a time. Drop log output instead of waiting.
  Serial.setTxTimeoutMs(0);
  delay(300);
  Serial.println("# flap clock starting");
  fleet_check_crash(fleet);

  lcdInit();
  pinMode(PIN_BOOT, INPUT_PULLUP);
  fleetSettings();
  applyInversion();
  bool imu = imuInit();  // also starts the I2C bus
  touchInit();
  Serial.printf("# IMU %s, colours %s\n", imu ? "found" : "not found", inverted ? "inverted" : "normal");
  Serial.print("# I2C devices:");
  for (uint8_t a = 0x08; a < 0x78; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) Serial.printf(" 0x%02X", a);
  }
  Serial.println();

  drawStatic();
  setTargets("0000", "00", "          ");
  // Edge test for the first few seconds: a 1 px white border and coloured corners
  // (red top-left, green top-right, blue bottom-left, yellow bottom-right). If the
  // border is cut off or there's a stripe beyond it, the panel offset is wrong.
  frame.drawRect(0, 0, SCR_W, SCR_H, COL_TEXT);
  frame.fillRect(0, 0, 6, 6, rgb(255, 0, 0));
  frame.fillRect(SCR_W - 6, 0, 6, 6, rgb(0, 255, 0));
  frame.fillRect(0, SCR_H - 6, 6, 6, rgb(0, 0, 255));
  frame.fillRect(SCR_W - 6, SCR_H - 6, 6, 6, rgb(255, 255, 0));
  pushFrame();

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  configTzTime(POSIX_TZ, NTP_SERVER);
  meterLock = xSemaphoreCreateMutex();
  lightsLock = xSemaphoreCreateMutex();
  lightCmds = xQueueCreate(12, sizeof(LightCmd));
  xTaskCreate(lightsTask, "lights", 8192, nullptr, 1, nullptr);
  xTaskCreate(meterTask, "meter", 8192, nullptr, 1, nullptr);
  fleet_begin();
  fleet_serve();
}

void loop() {
  static uint32_t lastTick = 0, lastImu = 0, lastLog = 0;
  static bool synced = false;
  static wl_status_t lastWifi = WL_IDLE_STATUS;
  fleet_loop();
  uint32_t now = millis();

  wl_status_t ws = WiFi.status();
  if (ws != lastWifi) {
    lastWifi = ws;
    Serial.printf("# wifi status %d%s\n", ws, ws == WL_CONNECTED ? (" ip " + WiFi.localIP().toString()).c_str() : "");
  }

  // The Wi-Fi library sometimes gives up after a failed join or a dropped link, so start again.
  static uint32_t wifiTryMs = 0;
  if (ws == WL_CONNECTED) {
    wifiTryMs = now;
  } else if (now - wifiTryMs > WIFI_RETRY_MS) {
    wifiTryMs = now;
    Serial.println("# wifi: joining again");
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }

  static bool edgeTestCleared = false;
  if (!edgeTestCleared && now > 8000) {
    edgeTestCleared = true;
    drawStatic();
    int a = SCR_W, b = -1;
    updateFlaps(flaps, now, &a, &b);  // redraw the cards before pushing, so nothing blinks
    pushFrame();
  }

  if (!synced && timeValid()) {
    synced = true;
    Serial.println("# time synced");
  }

  // BOOT button: toggle colour inversion and remember it.
  static bool lastBtn = true;
  static uint32_t lastBtnMs = 0;
  bool btn = digitalRead(PIN_BOOT);
  if (!btn && lastBtn && now - lastBtnMs > 300) {
    lastBtnMs = now;
    inverted = !inverted;
    applyInversion();
    fleet_store("invert");
    Serial.printf("# colours %s\n", inverted ? "inverted" : "normal");
  }
  lastBtn = btn;

  // Orientation: if gravity flips along the screen's long-axis-normal, turn the picture over.
  if (now - lastImu > 500) {
    lastImu = now;
    float ax, ay, az;
    if (imuAccel(ax, ay, az)) {
      if (now - lastLog > 5000) {
        lastLog = now;
        Serial.printf("# accel %.2f %.2f %.2f\n", ax, ay, az);
      }
      // In landscape the panel's short (172 px) side is vertical; that is the IMU's X axis.
      if (fabsf(ax) > 0.6f) {
        bool flip = ax < 0;  // ax ~ +0.8 g when upright (checked on the board)
        if (flip != upsideDown) {
          upsideDown = flip;
          Serial.printf("# orientation %s\n", upsideDown ? "flipped" : "normal");
          pushFrame();
        }
      }
    }
  }

  if (synced && now - lastTick >= 200) {
    lastTick = now;
    time_t t = time(nullptr);
    struct tm tmv;
    localtime_r(&t, &tmv);
    char hhmm[5], ss[3], date[16];
    strftime(hhmm, sizeof hhmm, "%H%M", &tmv);
    strftime(ss, sizeof ss, "%S", &tmv);
    strftime(date, sizeof date, "%a %d %b", &tmv);
    for (char *p = date; *p; p++) *p = toupper(*p);
    setTargets(hhmm, ss, date);
  }

  static Page page = PAGE_CLOCK;
  static uint32_t lastPageDraw = 0, lastTapMs = 0;
  uint32_t tapEdgeUs = 0;
  int tapX = -1, tapY = -1;
  bool tap = tapped(now, &tapEdgeUs, &tapX, &tapY);
  // Serial testing from the PC: 't' = tap (the top strip), '1'.. = tap that light, 'a' = tap All off,
  //  'f' = send the picture, 'd' = drop Wi-Fi.
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 't' || c == 'a' || (c >= '1' && c < '1' + NUM_LIGHTS)) {
      tap = true;
      tapEdgeUs = micros() | 1;
      Rect r = c == 't' ? EXIT_STRIP : c == 'a' ? ALL_OFF : lightRect(c - '1', NUM_LIGHTS);
      tapX = r.x + r.w / 2;
      tapY = r.y + r.h / 2;
    } else if (c == 'd') {
      WiFi.disconnect();
    } else if (c == 'f') {
      // Send the picture to the PC (tools/screenshot.py). Only here is it worth waiting for the port.
      Serial.setTxTimeoutMs(500);
      Serial.printf("\n#FRAME %d %d\n", SCR_W, SCR_H);
      const uint8_t *p = (const uint8_t *)frame.getBuffer();
      for (size_t left = SCR_W * SCR_H * 2; left;) {
        size_t n = Serial.write(p, min(left, (size_t)1024));
        if (!n) break;
        p += n;
        left -= n;
      }
      Serial.setTxTimeoutMs(0);
    }
  }
  Page before = page;
  if (tap) {
    lastTapMs = now;
    if (page == PAGE_CLOCK || page == PAGE_CODE) page = PAGE_ENERGY;
    else if (page == PAGE_ENERGY) page = PAGE_LIGHTS;
    else if (lightsTap(tapX, tapY)) page = PAGE_CLOCK;
  } else if (page == PAGE_CLOCK || page == PAGE_CODE) {
    page = *joinCode && now / CODE_TURN_MS % 2 ? PAGE_CODE : PAGE_CLOCK;
  } else if (now - lastTapMs > backAfterS * 1000UL) {
    page = PAGE_CLOCK;
    Serial.println("# timeout -> clock");
  }
  if (page != before) {
    lastPageDraw = 0;
    lightsOpen = page == PAGE_LIGHTS;
    if (lightsOpen) lightAsk(-1, false);  // look now rather than in 3 s
  }
  if (page != before && page == PAGE_CLOCK) {
    for (auto &f : flaps) {  // snap to the current time rather than rattling through
      f.shown = f.next = f.target;
      f.flipStart = 0;
    }
    drawStatic();
    int a = SCR_W, b = -1;
    updateFlaps(flaps, now, &a, &b);
    pushFrame();
  }
  static char shownCode[sizeof joinCode];
  if (page == PAGE_CODE && (page != before || strcmp(shownCode, joinCode))) {
    strcpy(shownCode, joinCode);
    message("ADD ME TO ESP FLEET", joinCode, "Type this code on its Devices page");
  }
  if (page == PAGE_ENERGY) {
    // The first draw shows the figures at once; after that they flip.
    bool first = lastPageDraw == 0;
    int a = SCR_W, b = -1;
    if (first || now - lastPageDraw >= 500) {
      lastPageDraw = now ? now : 1;
      if (drawEnergy(first)) a = 0, b = SCR_W - 1;
      if (first) {
        for (auto &f : powerFlaps) {
          f.shown = f.next = f.target;
          f.flipStart = 0;
        }
      }
    }
    updateFlaps(powerFlaps, now, &a, &b);
    pushFrame(a, b);
  }
  if (page == PAGE_LIGHTS && (tap || lastPageDraw == 0 || now - lastPageDraw >= 100)) {
    bool first = lastPageDraw == 0;
    lastPageDraw = now ? now : 1;
    if (drawLights(first)) pushFrame();
  }
  if (tap) Serial.printf("# tap -> page %d, screen updated %lu ms after touch, free heap %lu (largest %lu)\n",
                         page, (micros() - tapEdgeUs) / 1000, ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  if (page != PAGE_CLOCK) {
    delay(5);
    return;
  }

  int x0 = SCR_W, x1 = -1;
  uint32_t t0 = micros();
  updateFlaps(flaps, now, &x0, &x1);
  uint32_t t1 = micros();
  pushFrame(x0, x1);
  uint32_t t2 = micros();

  // Timing diagnostics.
  static uint32_t maxDraw = 0, maxPush = 0, maxGap = 0, worstGap = 0, lastLoop = 0, lastStat = 0;
  maxDraw = max(maxDraw, t1 - t0);
  maxPush = max(maxPush, t2 - t1);
  if (lastLoop && now > 15000) maxGap = max(maxGap, now - lastLoop);  // ignore start-up
  worstGap = max(worstGap, maxGap);
  lastLoop = now;
  if (now - lastStat > 2000) {
    lastStat = now;
    Serial.printf("# timing: draw %lu us, push %lu us, loop gap %lu ms, worst since boot %lu ms\n",
                  maxDraw, maxPush, maxGap, worstGap);
    maxDraw = maxPush = maxGap = 0;
  }
  delay(10);
}
