// Split-flap railway departure board clock
// Waveshare ESP32-C6-Touch-LCD-1.47 (172x320 JD9853 IPS LCD, QMI8658 IMU).
//
// The screen is used in landscape (320x172):
//
//   [1][4]  :  [3][7]                         <- big hour/minute flaps
//   [M][O][N] [1][6] [N][O][V]      [4][2]    <- date and seconds flaps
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
#include <Preferences.h>
#include <Wire.h>
#include <time.h>

#include <wifi_diag.h>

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
static void updateFlaps(uint32_t now, int *x0, int *x1) {
  for (auto &f : flaps) {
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

// ------------------------------------------------------------------ colour inversion (BOOT button)
static constexpr int PIN_BOOT = 9;
static Preferences prefs;
static bool inverted = false;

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
// *screenX gets the landscape x (0..319) of the tap, or -1 if unknown.
static bool tapped(uint32_t now, uint32_t *edgeUs, int *screenX) {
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
  if (havePos) Serial.printf("# touch panel x %d y %d -> screen x %d\n", px, py, *screenX);
  return true;
}

// ------------------------------------------------------------------ Wi-Fi tools
// Tap cycles: clock -> Connection -> Networks -> Channels -> Tests -> clock.
// After a minute without a tap it goes back to the clock.
static constexpr uint32_t PAGE_TIMEOUT_MS = 60000;

// ------------------------------------------------------------------ main
static bool timeValid() { return time(nullptr) > 1700000000; }

void setup() {
  Serial.begin(115200);
  // USB serial writes block when no PC program has the port open, which froze the
  // animation for seconds at a time. Drop log output instead of waiting.
  Serial.setTxTimeoutMs(0);
  delay(300);
  Serial.println("# flap clock starting");

  lcdInit();
  pinMode(PIN_BOOT, INPUT_PULLUP);
  prefs.begin("flapclock", false);
  // This panel shows colours inverted unless INVON is sent, so inversion is on by default.
  inverted = prefs.getBool("inv", true);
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
}

void loop() {
  static uint32_t lastTick = 0, lastImu = 0, lastLog = 0;
  static bool synced = false;
  static wl_status_t lastWifi = WL_IDLE_STATUS;
  uint32_t now = millis();

  wl_status_t ws = WiFi.status();
  if (ws != lastWifi) {
    lastWifi = ws;
    Serial.printf("# wifi status %d%s\n", ws, ws == WL_CONNECTED ? (" ip " + WiFi.localIP().toString()).c_str() : "");
  }

  static bool edgeTestCleared = false;
  if (!edgeTestCleared && now > 8000) {
    edgeTestCleared = true;
    drawStatic();
    int a = SCR_W, b = -1;
    updateFlaps(now, &a, &b);  // redraw the cards before pushing, so nothing blinks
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
    prefs.putBool("inv", inverted);
    applyInversion();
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

  // Tap: step through the Wi-Fi pages, then back to the clock.
  static int page = -1;  // -1 = clock
  static uint32_t lastTapMs = 0, lastPageDraw = 0;
  WifiDiag::poll();
  uint32_t tapEdgeUs = 0;
  int tapX = -1;
  bool tap = tapped(now, &tapEdgeUs, &tapX);
  // Serial testing from the PC: 't' or ']' = tap right (forward), '[' = tap left (back).
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 't' || c == ']' || c == '[') {
      tap = true;
      tapEdgeUs = micros() | 1;
      tapX = c == '[' ? 0 : SCR_W - 1;
    } else {
      WifiDiag::debugCommand(c);
    }
  }
  bool backToClock = false;
  if (tap) {
    // Right half goes forward, left half goes back. The clock sits between the
    // last page and the first, so left from the clock opens Tests.
    lastTapMs = now;
    bool back = tapX >= 0 && tapX < SCR_W / 2;
    if (back) page = page < 0 ? WifiDiag::PAGE_COUNT - 1 : page - 1;
    else page++;
    if (page < 0 || page >= WifiDiag::PAGE_COUNT) {
      backToClock = true;
    } else {
      WifiDiag::enter((WifiDiag::Page)page);
      lastPageDraw = 0;
    }
  } else if (page >= 0 && now - lastTapMs > PAGE_TIMEOUT_MS) {
    backToClock = true;
  }
  if (backToClock) {
    page = -1;
    WifiDiag::leave();
    for (auto &f : flaps) {  // snap to the current time rather than rattling through
      f.shown = f.next = f.target;
      f.flipStart = 0;
    }
    drawStatic();
    int a = SCR_W, b = -1;
    updateFlaps(now, &a, &b);
    pushFrame();
  }
  if (page >= 0 && (lastPageDraw == 0 || now - lastPageDraw >= 500)) {
    lastPageDraw = now;
    WifiDiag::draw((WifiDiag::Page)page, frame, u8f, SCR_W, SCR_H,
                   1.0f - (now - lastTapMs) / (float)PAGE_TIMEOUT_MS);
    pushFrame();
  }
  if (tap) Serial.printf("# tap -> page %d, screen updated %lu ms after touch, free heap %lu (largest %lu)\n",
                         page, (micros() - tapEdgeUs) / 1000, ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  if (page >= 0) {
    delay(5);
    return;
  }

  int x0 = SCR_W, x1 = -1;
  uint32_t t0 = micros();
  updateFlaps(now, &x0, &x1);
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
