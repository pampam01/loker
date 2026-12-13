#include "SensorService.h"
#include "Config.h"
#include "LockerCore.h"
#include "SharedState.h"
#include <Arduino.h>
#include <Wire.h>
#include <math.h>

namespace app {

static locker::DistanceFilter g_filters[3];

static bool mpuWriteReg(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(cfg::MPU_ADDR);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission(true) == 0;
}

static int16_t readMpuWord() {
  int hi = Wire.read();
  int lo = Wire.read();
  return int16_t((uint16_t(hi) << 8) | uint16_t(lo));
}

static void recoverI2CBus(uint8_t sda, uint8_t scl) {
  pinMode(sda, INPUT_PULLUP);
  pinMode(scl, INPUT_PULLUP);
  delay(5);
  if (digitalRead(sda) == LOW) {
    pinMode(scl, OUTPUT);
    for (int i = 0; i < 16; ++i) {
      digitalWrite(scl, LOW);
      delayMicroseconds(5);
      digitalWrite(scl, HIGH);
      delayMicroseconds(5);
      if (digitalRead(sda) == HIGH) break;
    }
    pinMode(sda, OUTPUT);
    digitalWrite(sda, LOW);
    delayMicroseconds(5);
    digitalWrite(scl, HIGH);
    delayMicroseconds(5);
    digitalWrite(sda, HIGH);
    delayMicroseconds(5);
  }
  pinMode(sda, INPUT);
  pinMode(scl, INPUT);
}

void SensorService::init() {
  for (uint8_t i = 0; i < 3; ++i) {
    digitalWrite(cfg::RELAY[i], HIGH); // Aktif LOW -> pastikan OFF sebelum OUTPUT
    pinMode(cfg::RELAY[i], OUTPUT);
    digitalWrite(cfg::RELAY[i], HIGH);

    pinMode(cfg::MAGNET[i], INPUT_PULLUP);
    pinMode(cfg::ECHO[i], INPUT);
  }
  pinMode(cfg::TRIG, OUTPUT);
  digitalWrite(cfg::TRIG, LOW);

  recoverI2CBus(cfg::I2C_SDA, cfg::I2C_SCL);
  Wire.begin(cfg::I2C_SDA, cfg::I2C_SCL);
  Wire.setTimeOut(30);
  Wire.setClock(100000);
}

static void pollDoors() {
  static int prevRaw[3] = {-1, -1, -1};
  static uint32_t changedAt[3] = {};
  uint32_t now = millis();

  for (uint8_t i = 0; i < 3; ++i) {
    int raw = digitalRead(cfg::MAGNET[i]);
    if (raw != prevRaw[i]) {
      prevRaw[i] = raw;
      changedAt[i] = now;
    }
    bool stable = locker::elapsed(now, changedAt[i], 80);
    writeDoorSensor(i, stable, raw == LOW, now);
  }
}

static void pollDistances() {
  static uint8_t slot = 0;
  static uint32_t lastAt = 0;
  static uint8_t invalidStreak[3] = {};
  uint32_t now = millis();
  if (!locker::elapsed(now, lastAt, 70)) return;
  lastAt = now;

  digitalWrite(cfg::TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(cfg::TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(cfg::TRIG, LOW);

  uint32_t us = pulseIn(cfg::ECHO[slot], HIGH, 8000UL);
  float cm = us ? (us * 0.0343f / 2.0f) : -1.0f;

  // Abaikan 1x miss ping ultrasonik sesaat; laporkan invalid jika gagal >= 2x beruntun
  if (cm >= 2.0f && cm <= 400.0f) {
    invalidStreak[slot] = 0;
    g_filters[slot].feed(cm, cfg::ENTER_CM[slot], cfg::LEAVE_CM[slot]);
  } else {
    if (invalidStreak[slot] < 2) ++invalidStreak[slot];
    if (invalidStreak[slot] >= 2) {
      g_filters[slot].feed(cm, cfg::ENTER_CM[slot], cfg::LEAVE_CM[slot]);
    }
  }
  writeDistanceSensor(slot, cm, g_filters[slot].value, millis());

  slot = (slot + 1) % 3;
}

static void pollMpu() {
  static uint32_t lastAt = 0;
  static uint32_t retryAt = 0;
  static bool awake = false;
  static float baselineG = 1.0f;
  static uint8_t calSamples = 0;
  static float calSum = 0.0f;
  static uint8_t shockStreak = 0;
  static float peakDeltaG = 0.0f;
  static uint32_t peakAt = 0;
  static uint32_t lastShockAt = 0;
  static bool everShocked = false;

  uint32_t now = millis();
  if (!locker::elapsed(now, lastAt, 40)) return;
  lastAt = now;

  if (!awake) {
    if (!locker::elapsed(now, retryAt, 2000)) return;
    retryAt = now;
    awake = mpuWriteReg(0x6B, 0x00) && mpuWriteReg(0x1B, 0x00) && mpuWriteReg(0x1C, 0x00);
    if (!awake) {
      MpuStatus st{};
      st.ready = false;
      st.shockAt = lastShockAt;
      st.shockValid = everShocked;
      writeMpuStatus(st);
      return;
    }
    calSamples = 0;
    calSum = 0.0f;
    shockStreak = 0;
  }

  Wire.beginTransmission(cfg::MPU_ADDR);
  Wire.write(0x3B);
  if (Wire.endTransmission(true) != 0 ||
      Wire.requestFrom(cfg::MPU_ADDR, uint8_t(14), uint8_t(true)) != 14) {
    awake = false;
    MpuStatus st{};
    st.ready = false;
    st.shockAt = lastShockAt;
    st.shockValid = everShocked;
    writeMpuStatus(st);
    return;
  }

  float ax = readMpuWord() / 16384.0f;
  float ay = readMpuWord() / 16384.0f;
  float az = readMpuWord() / 16384.0f;
  readMpuWord(); // Lewati suhu internal
  float gx = readMpuWord() / 131.0f;
  float gy = readMpuWord() / 131.0f;
  float gz = readMpuWord() / 131.0f;

  float totalG = sqrtf(ax * ax + ay * ay + az * az);
  float maxGyro = fmaxf(fabsf(gx), fmaxf(fabsf(gy), fabsf(gz)));

  // Kalibrasi baseline diam otomatis (15 sampel awal) agar offset bawaan sensor tidak memicu alarm
  if (calSamples < 15) {
    calSum += totalG;
    ++calSamples;
    baselineG = calSum / float(calSamples);
    MpuStatus st{};
    st.ready = true;
    st.sampledAt = now;
    st.shockAt = lastShockAt;
    st.shockValid = everShocked;
    writeMpuStatus(st);
    return;
  }

  float deltaG = fabsf(totalG - baselineG);
  if (deltaG < 0.04f && maxGyro < 5.0f) {
    // Adaptasi lambat baseline saat benar-benar diam
    baselineG = baselineG * 0.98f + totalG * 0.02f;
  }

  if (deltaG >= peakDeltaG || locker::elapsed(now, peakAt, 2000)) {
    peakDeltaG = deltaG;
    peakAt = now;
  }

  // Butuh 2 sampel berturut-turut (>= 80ms) untuk menolak spike listrik sesaat
  if (deltaG >= cfg::SHOCK_G || maxGyro >= cfg::SHOCK_DPS) {
    if (shockStreak < 2) ++shockStreak;
    if (shockStreak >= 2) {
      lastShockAt = now;
      everShocked = true;
    }
  } else {
    shockStreak = 0;
  }

  MpuStatus st;
  st.ready = true;
  st.deltaG = deltaG;
  st.peakDeltaG = peakDeltaG;
  st.sampledAt = now;
  st.shockAt = lastShockAt;
  st.shockValid = everShocked;
  writeMpuStatus(st);
}

void SensorService::poll() {
  pollDoors();
  pollDistances();
  pollMpu();
}

} // namespace app
