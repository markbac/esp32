// Waveshare ESP32-C5-Touch-LCD-2.8 sensor test.
//
// Talks to the onboard sensors directly over I2C, with no extra libraries:
//   QMI8658  6-axis IMU (accelerometer + gyroscope + die temperature), 0x6B or 0x6A
//   SHTC3    temperature and relative humidity, 0x70
//
// On start it scans the I2C bus and prints what it finds, then prints one
// JSON line every 500 ms, for example:
//   {"ax":0.01,"ay":-0.02,"az":1.00,"gx":0.3,"gy":-0.1,"gz":0.0,"imu_t":27.4,"t":23.81,"rh":45.2}

#include <Arduino.h>
#include <Wire.h>

static constexpr int PIN_SDA = 0;
static constexpr int PIN_SCL = 1;

// ---------------------------------------------------------------- QMI8658
static constexpr uint8_t QMI_WHO_AM_I = 0x00;  // reads 0x05
static constexpr uint8_t QMI_CTRL1 = 0x02;
static constexpr uint8_t QMI_CTRL2 = 0x03;  // accelerometer range and rate
static constexpr uint8_t QMI_CTRL3 = 0x04;  // gyroscope range and rate
static constexpr uint8_t QMI_CTRL7 = 0x08;  // sensor enables
static constexpr uint8_t QMI_TEMP_L = 0x33;  // TEMP_L..GZ_H are 14 consecutive bytes
static constexpr uint8_t QMI_RESET = 0x60;

static constexpr float ACC_LSB_PER_G = 4096.0f;   // +-8 g
static constexpr float GYR_LSB_PER_DPS = 64.0f;   // +-512 dps

static uint8_t qmiAddr = 0;

static bool writeReg(uint8_t addr, uint8_t reg, uint8_t val) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

static bool readRegs(uint8_t addr, uint8_t reg, uint8_t *buf, size_t len) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(addr, (uint8_t)len) != len) return false;
  for (size_t i = 0; i < len; i++) buf[i] = Wire.read();
  return true;
}

static bool qmiInit() {
  for (uint8_t addr : {0x6B, 0x6A}) {
    uint8_t id = 0;
    if (readRegs(addr, QMI_WHO_AM_I, &id, 1) && id == 0x05) {
      qmiAddr = addr;
      break;
    }
  }
  if (!qmiAddr) return false;

  writeReg(qmiAddr, QMI_RESET, 0xB0);  // soft reset
  delay(20);
  writeReg(qmiAddr, QMI_CTRL1, 0x40);  // register address auto-increment
  writeReg(qmiAddr, QMI_CTRL2, 0x26);  // accel +-8 g, ~125 Hz
  writeReg(qmiAddr, QMI_CTRL3, 0x56);  // gyro +-512 dps, ~125 Hz
  writeReg(qmiAddr, QMI_CTRL7, 0x03);  // enable accel + gyro
  delay(50);
  return true;
}

struct ImuReading {
  float ax, ay, az;  // g
  float gx, gy, gz;  // degrees per second
  float temp;        // degC, chip die temperature
};

static bool qmiRead(ImuReading &r) {
  uint8_t b[14];
  if (!readRegs(qmiAddr, QMI_TEMP_L, b, sizeof b)) return false;
  auto s16 = [&](int i) { return (int16_t)(b[i] | (b[i + 1] << 8)); };
  r.temp = s16(0) / 256.0f;
  r.ax = s16(2) / ACC_LSB_PER_G;
  r.ay = s16(4) / ACC_LSB_PER_G;
  r.az = s16(6) / ACC_LSB_PER_G;
  r.gx = s16(8) / GYR_LSB_PER_DPS;
  r.gy = s16(10) / GYR_LSB_PER_DPS;
  r.gz = s16(12) / GYR_LSB_PER_DPS;
  return true;
}

// ---------------------------------------------------------------- SHTC3
static constexpr uint8_t SHTC3_ADDR = 0x70;

static bool shtcCmd(uint16_t cmd) {
  Wire.beginTransmission(SHTC3_ADDR);
  Wire.write(cmd >> 8);
  Wire.write(cmd & 0xFF);
  return Wire.endTransmission() == 0;
}

static uint8_t crc8(const uint8_t *data, size_t len) {
  uint8_t crc = 0xFF;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; bit++) crc = (crc & 0x80) ? (crc << 1) ^ 0x31 : crc << 1;
  }
  return crc;
}

static bool shtcRead(float &tempC, float &rh) {
  if (!shtcCmd(0x3517)) return false;  // wake up
  delayMicroseconds(300);
  if (!shtcCmd(0x7866)) return false;  // measure, normal mode, temperature first, no clock stretching
  delay(15);
  uint8_t b[6];
  if (Wire.requestFrom(SHTC3_ADDR, (uint8_t)6) != 6) return false;
  for (auto &x : b) x = Wire.read();
  shtcCmd(0xB098);  // back to sleep
  if (crc8(b, 2) != b[2] || crc8(b + 3, 2) != b[5]) return false;
  tempC = -45.0f + 175.0f * ((b[0] << 8) | b[1]) / 65536.0f;
  rh = 100.0f * ((b[3] << 8) | b[4]) / 65536.0f;
  return true;
}

static bool shtcPresent() {
  if (!shtcCmd(0x3517)) return false;
  delayMicroseconds(300);
  if (!shtcCmd(0xEFC8)) return false;  // read ID
  uint8_t b[3];
  if (Wire.requestFrom(SHTC3_ADDR, (uint8_t)3) != 3) return false;
  for (auto &x : b) x = Wire.read();
  shtcCmd(0xB098);
  return crc8(b, 2) == b[2];
}

// ---------------------------------------------------------------- main
static bool haveShtc = false;

void setup() {
  Serial.begin(115200);
  delay(1500);  // give the USB serial port time to come up

  Wire.begin(PIN_SDA, PIN_SCL, 400000);

  Serial.print("# I2C devices:");
  for (uint8_t a = 0x08; a < 0x78; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) Serial.printf(" 0x%02X", a);
  }
  Serial.println();

  bool haveImu = qmiInit();
  haveShtc = shtcPresent();
  Serial.printf("# QMI8658: %s", haveImu ? "found" : "NOT found");
  if (haveImu) Serial.printf(" at 0x%02X", qmiAddr);
  Serial.printf(", SHTC3: %s\n", haveShtc ? "found" : "NOT found");
}

void loop() {
  String line = "{";
  ImuReading imu;
  if (qmiAddr && qmiRead(imu)) {
    line += "\"ax\":" + String(imu.ax, 3) + ",\"ay\":" + String(imu.ay, 3) + ",\"az\":" + String(imu.az, 3);
    line += ",\"gx\":" + String(imu.gx, 2) + ",\"gy\":" + String(imu.gy, 2) + ",\"gz\":" + String(imu.gz, 2);
    line += ",\"imu_t\":" + String(imu.temp, 2) + ",";
  }
  float t, rh;
  if (haveShtc && shtcRead(t, rh)) {
    line += "\"t\":" + String(t, 2) + ",\"rh\":" + String(rh, 1) + ",";
  }
  if (line.endsWith(",")) line.remove(line.length() - 1);
  line += "}";
  Serial.println(line);
  delay(500);
}
