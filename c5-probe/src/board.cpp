#include "board.h"

#include <SPI.h>
#include <Wire.h>

namespace Board {

static constexpr int PIN_SDA = 0, PIN_SCL = 1, PIN_TP_INT = 5;
static constexpr int PIN_SCLK = 6, PIN_MOSI = 7, PIN_DC = 9, PIN_LCD_CS = 10, PIN_SD_CS = 23;
static constexpr uint32_t SPI_HZ = 80000000;

// ------------------------------------------------------------------ I2C helpers
static bool writeReg(uint8_t addr, uint8_t reg, const uint8_t *data, size_t len) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (len) Wire.write(data, len);
  return Wire.endTransmission() == 0;
}
static bool writeReg8(uint8_t addr, uint8_t reg, uint8_t v) { return writeReg(addr, reg, &v, 1); }
static bool readRegs(uint8_t addr, uint8_t reg, uint8_t *buf, size_t len) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(addr, (uint8_t)len) != len) return false;
  for (size_t i = 0; i < len; i++) buf[i] = Wire.read();
  return true;
}

// ------------------------------------------------------------------ CH32V003 IO expander
static constexpr uint8_t IO_ADDR = 0x24, IO_MODE = 0x02, IO_OUT = 0x03, IO_PWM = 0x05, IO_ADC = 0x06;
static constexpr uint8_t EXIO_TP_RST = 0, EXIO_LCD_RST = 1, EXIO_PA = 3;
static uint8_t ioOut = 0, ioDir = 0;

static bool ioInit() {
  ioDir = (1 << EXIO_TP_RST) | (1 << EXIO_LCD_RST) | (1 << EXIO_PA);
  ioOut = (1 << EXIO_TP_RST) | (1 << EXIO_LCD_RST);  // resets released, amplifier off
  return writeReg8(IO_ADDR, IO_OUT, ioOut) && writeReg8(IO_ADDR, IO_MODE, ioDir);
}
static void ioSet(uint8_t pin, bool level) {
  if (level) ioOut |= 1 << pin;
  else ioOut &= ~(1 << pin);
  writeReg8(IO_ADDR, IO_OUT, ioOut);
}

void backlight(uint8_t percent) {
  if (percent > 100) percent = 100;
  writeReg8(IO_ADDR, IO_PWM, percent * 255 / 100);
}

bool battery(float &volts) {
  uint32_t sum = 0;
  for (int i = 0; i < 4; i++) {
    uint8_t b[2];
    if (!readRegs(IO_ADDR, IO_ADC, b, 2)) return false;
    uint16_t s = b[0] | (b[1] << 8);
    if (s > 1023) return false;
    sum += s;
  }
  volts = sum / 4.0f * 3.3f / 1023.0f * 3.0f;  // 3:1 divider
  return true;
}

// ------------------------------------------------------------------ ST7789
static SPIClass lcdSpi(FSPI);
static SPISettings spiSettings(SPI_HZ, MSBFIRST, SPI_MODE0);

static void lcdCmd(uint8_t cmd, const uint8_t *data = nullptr, size_t len = 0) {
  lcdSpi.beginTransaction(spiSettings);
  digitalWrite(PIN_LCD_CS, LOW);
  digitalWrite(PIN_DC, LOW);
  lcdSpi.transfer(cmd);
  if (len) {
    digitalWrite(PIN_DC, HIGH);
    lcdSpi.writeBytes(data, len);
  }
  digitalWrite(PIN_LCD_CS, HIGH);
  lcdSpi.endTransaction();
}

static void lcdInit() {
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);  // SD card shares the bus
  pinMode(PIN_LCD_CS, OUTPUT);
  pinMode(PIN_DC, OUTPUT);
  digitalWrite(PIN_LCD_CS, HIGH);
  lcdSpi.begin(PIN_SCLK, -1, PIN_MOSI, PIN_LCD_CS);

  ioSet(EXIO_LCD_RST, false);
  delay(50);
  ioSet(EXIO_LCD_RST, true);
  delay(120);

  // Waveshare's init sequence. RAMCTRL (B0) 0x00,0xE8 selects little-endian
  // RGB565, so a GFXcanvas16 buffer can be sent as-is.
  struct Step { uint8_t cmd; uint8_t len; uint8_t data[14]; };
  static const Step seq[] = {
      {0x11, 0, {}},
      {0x36, 1, {0x00}},
      {0x3A, 1, {0x05}},
      {0xB0, 2, {0x00, 0xE8}},
      {0xB2, 5, {0x0C, 0x0C, 0x00, 0x33, 0x33}},
      {0xB7, 1, {0x75}},
      {0xBB, 1, {0x1A}},
      {0xC0, 1, {0x2C}},
      {0xC2, 2, {0x01, 0xFF}},
      {0xC3, 1, {0x13}},
      {0xC4, 1, {0x20}},
      {0xC6, 1, {0x0F}},
      {0xD0, 2, {0xA4, 0xA1}},
      {0xD6, 1, {0xA1}},
      {0xE0, 14, {0xD0, 0x0D, 0x14, 0x0D, 0x0D, 0x09, 0x38, 0x44, 0x4E, 0x3A, 0x17, 0x18, 0x2F, 0x30}},
      {0xE1, 14, {0xD0, 0x09, 0x0F, 0x08, 0x07, 0x14, 0x37, 0x44, 0x4D, 0x38, 0x15, 0x16, 0x2C, 0x2E}},
      {0x21, 0, {}},  // inversion on (IPS panel)
  };
  for (const Step &s : seq) {
    lcdCmd(s.cmd, s.data, s.len);
    if (s.cmd == 0x11) delay(120);
  }
}

void push(const uint16_t *frame) {
  static const uint8_t caset[] = {0, 0, (W - 1) >> 8, (W - 1) & 0xFF};
  static const uint8_t raset[] = {0, 0, (H - 1) >> 8, (H - 1) & 0xFF};
  static bool on = false;
  lcdCmd(0x2A, caset, 4);
  lcdCmd(0x2B, raset, 4);
  lcdSpi.beginTransaction(spiSettings);
  digitalWrite(PIN_LCD_CS, LOW);
  digitalWrite(PIN_DC, LOW);
  lcdSpi.transfer(0x2C);
  digitalWrite(PIN_DC, HIGH);
  lcdSpi.writeBytes((const uint8_t *)frame, W * H * 2);
  digitalWrite(PIN_LCD_CS, HIGH);
  lcdSpi.endTransaction();
  if (!on) {  // display on only after the first frame, so no garbage shows
    lcdCmd(0x29);
    on = true;
  }
}

// ------------------------------------------------------------------ CST3530 touch
static constexpr uint8_t TP_ADDR = 0x58;
static constexpr uint32_t TP_DATA = 0xD0070000, TP_END = 0xD00002AB;
static bool touchOk = false;

static bool tpRead(uint32_t reg, uint8_t *buf, size_t len) {
  Wire.beginTransmission(TP_ADDR);
  for (int s = 24; s >= 0; s -= 8) Wire.write((uint8_t)(reg >> s));
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(TP_ADDR, (uint8_t)len) != len) return false;
  for (size_t i = 0; i < len; i++) buf[i] = Wire.read();
  return true;
}
static void tpEnd() {
  Wire.beginTransmission(TP_ADDR);
  for (int s = 24; s >= 0; s -= 8) Wire.write((uint8_t)(TP_END >> s));
  Wire.endTransmission();
}

bool touch(int &x, int &y) {
  if (!touchOk) return false;
  uint8_t b[9];
  if (!tpRead(TP_DATA, b, sizeof b)) return false;
  tpEnd();
  int n = b[3] & 0x0F;
  if (n == 0 || (b[8] & 0xF0) == 0) return false;
  x = ((b[7] & 0x0F) << 8) | b[4];
  y = ((b[7] & 0xF0) << 4) | b[5];
  x = constrain(x, 0, W - 1);
  y = constrain(y, 0, H - 1);
  return true;
}

// ------------------------------------------------------------------ QMI8658 + SHTC3
static uint8_t qmiAddr = 0;
static bool shtcOk = false;

static bool qmiInit() {
  for (uint8_t a : {0x6B, 0x6A}) {
    uint8_t id = 0;
    if (readRegs(a, 0x00, &id, 1) && id == 0x05) {
      qmiAddr = a;
      break;
    }
  }
  if (!qmiAddr) return false;
  writeReg8(qmiAddr, 0x60, 0xB0);  // soft reset
  delay(20);
  writeReg8(qmiAddr, 0x02, 0x40);  // auto-increment
  writeReg8(qmiAddr, 0x03, 0x26);  // accel +-8 g, ~125 Hz
  writeReg8(qmiAddr, 0x04, 0x56);  // gyro +-512 dps, ~125 Hz
  writeReg8(qmiAddr, 0x08, 0x03);  // enable both
  return true;
}

bool imu(Motion &m) {
  if (!qmiAddr) return false;
  uint8_t b[12];
  if (!readRegs(qmiAddr, 0x35, b, sizeof b)) return false;
  auto s16 = [&](int i) { return (int16_t)(b[i] | (b[i + 1] << 8)); };
  m.ax = s16(0) / 4096.0f;
  m.ay = s16(2) / 4096.0f;
  m.az = s16(4) / 4096.0f;
  m.gx = s16(6) / 64.0f;
  m.gy = s16(8) / 64.0f;
  m.gz = s16(10) / 64.0f;
  return true;
}

static bool shtcCmd(uint16_t c) {
  Wire.beginTransmission(0x70);
  Wire.write(c >> 8);
  Wire.write(c & 0xFF);
  return Wire.endTransmission() == 0;
}
static uint8_t crc8(const uint8_t *d, size_t n) {
  uint8_t crc = 0xFF;
  for (size_t i = 0; i < n; i++) {
    crc ^= d[i];
    for (int k = 0; k < 8; k++) crc = (crc & 0x80) ? (crc << 1) ^ 0x31 : crc << 1;
  }
  return crc;
}

bool climate(float &tempC, float &rh) {
  if (!shtcOk) return false;
  if (!shtcCmd(0x3517)) return false;  // wake
  delayMicroseconds(300);
  if (!shtcCmd(0x7866)) return false;  // measure, T first
  delay(15);
  uint8_t b[6];
  if (Wire.requestFrom((uint8_t)0x70, (uint8_t)6) != 6) return false;
  for (auto &x : b) x = Wire.read();
  shtcCmd(0xB098);  // sleep
  if (crc8(b, 2) != b[2] || crc8(b + 3, 2) != b[5]) return false;
  tempC = -45.0f + 175.0f * ((b[0] << 8) | b[1]) / 65536.0f;
  rh = 100.0f * ((b[3] << 8) | b[4]) / 65536.0f;
  return true;
}

bool hasImu() { return qmiAddr != 0; }
bool hasClimate() { return shtcOk; }
bool hasTouch() { return touchOk; }

// ------------------------------------------------------------------ start-up
bool begin() {
  Wire.begin(PIN_SDA, PIN_SCL, 400000);
  bool io = false;
  for (int i = 0; i < 20 && !io; i++) {  // the CH32 can take a moment after power-up
    io = ioInit();
    if (!io) delay(100);
  }
  backlight(0);
  lcdInit();

  pinMode(PIN_TP_INT, INPUT);
  ioSet(EXIO_TP_RST, false);
  delay(100);
  ioSet(EXIO_TP_RST, true);
  delay(300);
  Wire.beginTransmission(TP_ADDR);
  touchOk = Wire.endTransmission() == 0;

  qmiInit();
  shtcOk = shtcCmd(0x3517);
  if (shtcOk) shtcCmd(0xB098);

  Serial.printf("# board: io %s, touch %s, imu %s, shtc3 %s\n", io ? "ok" : "MISSING", touchOk ? "ok" : "MISSING",
                qmiAddr ? "ok" : "MISSING", shtcOk ? "ok" : "MISSING");
  return io;
}

}  // namespace Board
