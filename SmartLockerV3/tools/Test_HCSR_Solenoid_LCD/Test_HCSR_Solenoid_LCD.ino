/*
  Test_HCSR_Solenoid_LCD.ino — Uji gabungan 3 HC-SR04 + 3 Solenoid + LCD I2C + MPU6050 + Buzzer + Keypad PIN
  Pinout:
  - TRIG gabungan = GPIO 26
  - ECHO          = {25, 27, 34} (ATAS, TENGAH, BAWAH)
  - RELAY (LOW)   = {32, 33, 23} (ATAS, TENGAH, BAWAH)
  - LCD + MPU6050 = SDA 21, SCL 22 (auto-scan & rescan tiap 2 dtk bila belum terdeteksi)
  - BUZZER        = GPIO 12 (strapping pin: harus LOW saat boot; pakai 2-kaki/active-HIGH)
  - KEYPAD 4x4    = R{15, 2, 0, 4}, C{16, 17, 5, 18}
    * Tekan 1/2/3 : kosong (>=10cm) langsung buka 5 dtk; terisi (<10cm) minta PIN 1234 + #
    * Tekan A/B/C : tes langsung solenoid 1/2/3 selama 5 dtk
    * Tekan *     : hapus/batal input PIN, matikan solenoid, atau hentikan bunyi buzzer
*/
#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

constexpr uint8_t TRIG_PIN     = 26;
constexpr uint8_t ECHO_PIN[3]  = {25, 27, 34};
constexpr uint8_t RELAY_PIN[3] = {32, 33, 23};
constexpr const char* POS[3]   = {"ATAS", "TENGAH", "BAWAH"};
constexpr const char* TEST_PIN = "1234";

constexpr uint8_t I2C_SDA      = 21;
constexpr uint8_t I2C_SCL      = 22;

constexpr uint8_t BUZZER_PIN     = 12;    // Jangan pakai modul active-LOW di GPIO 12 (gagal boot)
constexpr bool    BUZZER_PASSIVE = false; // false = buzzer aktif (HIGH), true = buzzer pasif (tone 2kHz)

constexpr float   SHOCK_G      = 0.09f; // Ambang guncangan akselerometer (sama dengan Config.h)
constexpr float   SHOCK_DPS    = 45.0f; // Ambang kecepatan sudut giroskop (deg/s)

constexpr uint8_t ROWS[4] = {15, 2, 0, 4};
constexpr uint8_t COLS[4] = {16, 17, 5, 18};
constexpr char KEYS[4][4] = {
  {'1', '2', '3', 'A'},
  {'4', '5', '6', 'B'},
  {'7', '8', '9', 'C'},
  {'*', '0', '#', 'D'}
};

constexpr uint32_t PULSE_MS      = 5000;
constexpr uint32_t ALARM_HOLD_MS = 3000;
constexpr uint32_t RELAY_MUTE_MS = 450;

LiquidCrystal_I2C* lcd = nullptr;
uint8_t  lcdAddr      = 0;
uint8_t  mpuAddr      = 0;
bool     mpuAwake     = false;
bool     mpuCalDone   = false;
float    mpuBaselineG = 1.0f;
float    mpuLastDelta = 0.0f;
float    mpuLastGyro  = 0.0f;
float    alarmPeakG   = 0.0f;
uint32_t alarmUntil   = 0;
uint32_t mpuMuteUntil = 0;

int      activeSlot = -1;
uint32_t relayAt    = 0;

int      pinSlot    = -1;
char     pinBuf[9]  = {};
uint8_t  pinLen     = 0;
uint32_t msgUntil   = 0;
char     msg1[17]   = {};
char     msg2[17]   = {};
bool     lcdForce   = false;

static void buzzerSet(bool on) {
  if (BUZZER_PASSIVE) {
    if (on) {
      tone(BUZZER_PIN, 2000);
    } else {
      noTone(BUZZER_PIN);
      digitalWrite(BUZZER_PIN, LOW);
    }
  } else {
    digitalWrite(BUZZER_PIN, on ? HIGH : LOW);
  }
}

static void stopAlarm() {
  alarmUntil = 0;
  alarmPeakG = 0.0f;
  buzzerSet(false);
}

static void recoverI2CBus(uint8_t sda, uint8_t scl) {
  pinMode(sda, INPUT_PULLUP);
  pinMode(scl, INPUT_PULLUP);
  delay(5);
  if (digitalRead(sda) == LOW) {
    pinMode(scl, OUTPUT);
    for (int i = 0; i < 16; ++i) {
      digitalWrite(scl, LOW); delayMicroseconds(5);
      digitalWrite(scl, HIGH); delayMicroseconds(5);
      if (digitalRead(sda) == HIGH) break;
    }
    pinMode(sda, OUTPUT);
    digitalWrite(sda, LOW); delayMicroseconds(5);
    digitalWrite(scl, HIGH); delayMicroseconds(5);
    digitalWrite(sda, HIGH); delayMicroseconds(5);
  }
  pinMode(sda, INPUT);
  pinMode(scl, INPUT);
}

static bool mpuWrite(uint8_t addr, uint8_t reg, uint8_t val) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission(true) == 0;
}

static int16_t readWord() {
  int hi = Wire.read();
  int lo = Wire.read();
  return int16_t((uint16_t(hi) << 8) | uint16_t(lo));
}

static void lcdPulse4(uint8_t nib) {
  uint8_t data = (nib & 0xF0) | LCD_BACKLIGHT; // Backlight tetap ON selama re-sync
  Wire.beginTransmission(lcdAddr);
  Wire.write(data | En);
  Wire.endTransmission();
  delayMicroseconds(1);
  Wire.beginTransmission(lcdAddr);
  Wire.write(data & ~En);
  Wire.endTransmission();
  delayMicroseconds(50);
}

static void fastLcdResync() {
  if (!lcd || lcdAddr == 0) return;
  delay(45); // Tunggu transien saat solenoid balik (OFF) selesai
  Wire.beginTransmission(lcdAddr);
  if (Wire.endTransmission() != 0) {
    Wire.end();
    recoverI2CBus(I2C_SDA, I2C_SCL);
    Wire.begin(I2C_SDA, I2C_SCL);
    Wire.setTimeOut(30);
    Wire.setClock(100000);
  }
  // Sinkronisasi ulang mode 4-bit HD44780 (~12 ms) tanpa mematikan backlight
  lcdPulse4(0x30); delayMicroseconds(4500);
  lcdPulse4(0x30); delayMicroseconds(4500);
  lcdPulse4(0x30); delayMicroseconds(150);
  lcdPulse4(0x20);
  lcd->command(LCD_FUNCTIONSET | LCD_4BITMODE | LCD_2LINE | LCD_5x8DOTS);
  lcd->display();
  lcd->leftToRight();
  lcd->backlight();
  lcd->clear();
  lcdForce = true;
}

static void lcdShow(const char* a, const char* b) {
  if (!lcd) return;
  static char p1[17] = {}, p2[17] = {};
  char l1[17], l2[17];
  snprintf(l1, sizeof(l1), "%-16.16s", a ? a : "");
  snprintf(l2, sizeof(l2), "%-16.16s", b ? b : "");
  if (lcdForce || strcmp(l1, p1) != 0) {
    lcd->setCursor(0, 0);
    lcd->print(l1);
    memcpy(p1, l1, 17);
  }
  if (lcdForce || strcmp(l2, p2) != 0) {
    lcd->setCursor(0, 1);
    lcd->print(l2);
    memcpy(p2, l2, 17);
  }
  lcdForce = false;
}

static void scanI2CAndInitLcd() {
  uint8_t foundLcd = 0;
  uint8_t foundMpu = 0;
  int sdaIdle = digitalRead(I2C_SDA);
  int sclIdle = digitalRead(I2C_SCL);

  Serial.printf("[I2C] Level pin idle: SDA(21)=%d SCL(22)=%d | Scan: ", sdaIdle, sclIdle);
  for (uint8_t addr = 1; addr < 127; ++addr) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      Serial.printf("0x%02X ", addr);
      if ((addr >= 0x20 && addr <= 0x27) || (addr >= 0x38 && addr <= 0x3F)) {
        if (foundLcd == 0) foundLcd = addr;
      }
      if (addr == 0x68 || addr == 0x69) {
        if (foundMpu == 0) foundMpu = addr;
      }
    }
  }
  Serial.println();

  if (foundMpu != 0) mpuAddr = foundMpu;

  if (foundLcd != 0 && lcd == nullptr) {
    lcdAddr = foundLcd;
    lcd = new LiquidCrystal_I2C(lcdAddr, 16, 2);
    lcd->init();
    Wire.setTimeOut(30);
    Wire.setClock(100000);
    lcd->backlight();
    lcdShow("TES HC+MPU+RELAY", "LCD OK!");
    Serial.printf("[LCD] Inisialisasi sukses di alamat 0x%02X\n", lcdAddr);
  } else if (foundLcd == 0) {
    Serial.println("[LCD] TIDAK TERDETEKSI! Cek VCC 5V, GND, SDA=21, SCL=22.");
  }
}

static void setTempMsg(const char* a, const char* b, uint32_t durMs) {
  snprintf(msg1, sizeof(msg1), "%-16.16s", a ? a : "");
  snprintf(msg2, sizeof(msg2), "%-16.16s", b ? b : "");
  msgUntil = millis() + durMs;
}

static void cancelPin() {
  pinSlot = -1;
  pinLen = 0;
  pinBuf[0] = '\0';
}

static void allRelaysOff(bool resyncLcd = true) {
  bool wasActive = (activeSlot >= 0);
  for (uint8_t i = 0; i < 3; ++i) {
    digitalWrite(RELAY_PIN[i], HIGH); // Aktif LOW -> HIGH = OFF
  }
  activeSlot = -1;
  if (wasActive) {
    mpuMuteUntil = millis() + RELAY_MUTE_MS;
    if (resyncLcd) fastLcdResync();
  }
}

static void triggerRelay(uint8_t slot) {
  bool wasActive = (activeSlot >= 0);
  allRelaysOff(false);
  if (wasActive) delay(150); // Jeda aman saat pindah cepat antar solenoid
  cancelPin();
  stopAlarm();
  digitalWrite(RELAY_PIN[slot], LOW); // Aktif LOW -> LOW = ON
  activeSlot = slot;
  relayAt = millis();
  mpuMuteUntil = relayAt + RELAY_MUTE_MS;
  fastLcdResync();
  Serial.printf("[RELAY ON] Loker %u (%s, GPIO %u) selama 5 detik\n",
                slot + 1, POS[slot], RELAY_PIN[slot]);
}

static float readCm(uint8_t echoPin) {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  uint32_t us = pulseIn(echoPin, HIGH, 15000UL);
  return us ? (us * 0.0343f / 2.0f) : -1.0f;
}

static char scanKeypadOnce() {
  char found = 0;
  uint8_t count = 0;
  for (uint8_t c = 0; c < 4; ++c) {
    digitalWrite(COLS[c], LOW);
    pinMode(COLS[c], OUTPUT);
    delayMicroseconds(5);
    for (uint8_t r = 0; r < 4; ++r) {
      if (digitalRead(ROWS[r]) == LOW) {
        found = KEYS[r][c];
        ++count;
      }
    }
    pinMode(COLS[c], INPUT);
  }
  return (count == 1) ? found : 0;
}

static void pollMpu(uint32_t now) {
  static uint32_t lastAt = 0;
  static uint32_t retryAt = 0;
  static uint8_t  calSamples = 0;
  static float    calSum = 0.0f;
  static uint8_t  shockStreak = 0;

  if (uint32_t(now - lastAt) < 40) return;
  lastAt = now;

  if (mpuAddr == 0) return;

  if (!mpuAwake) {
    if (uint32_t(now - retryAt) < 1000) return;
    retryAt = now;
    mpuAwake = mpuWrite(mpuAddr, 0x6B, 0x00) &&
               mpuWrite(mpuAddr, 0x1B, 0x00) &&
               mpuWrite(mpuAddr, 0x1C, 0x00);
    if (!mpuAwake) return;
    calSamples = 0;
    calSum = 0.0f;
    mpuCalDone = false;
    shockStreak = 0;
  }

  Wire.beginTransmission(mpuAddr);
  Wire.write(0x3B);
  if (Wire.endTransmission(true) != 0 ||
      Wire.requestFrom(mpuAddr, uint8_t(14), uint8_t(true)) != 14) {
    mpuAwake = false;
    mpuCalDone = false;
    return;
  }

  float ax = readWord() / 16384.0f;
  float ay = readWord() / 16384.0f;
  float az = readWord() / 16384.0f;
  readWord(); // Lewati suhu
  float gx = readWord() / 131.0f;
  float gy = readWord() / 131.0f;
  float gz = readWord() / 131.0f;

  float totalG = sqrtf(ax * ax + ay * ay + az * az);
  float maxGyro = fmaxf(fabsf(gx), fmaxf(fabsf(gy), fabsf(gz)));

  if (calSamples < 15) {
    calSum += totalG;
    ++calSamples;
    mpuBaselineG = calSum / float(calSamples);
    if (calSamples >= 15) mpuCalDone = true;
    return;
  }

  float deltaG = fabsf(totalG - mpuBaselineG);
  mpuLastDelta = deltaG;
  mpuLastGyro = maxGyro;

  if (deltaG < 0.04f && maxGyro < 5.0f) {
    mpuBaselineG = mpuBaselineG * 0.98f + totalG * 0.02f;
  }

  // Abaikan getaran mekanis saat solenoid aktif atau baru berpindah posisi
  if (activeSlot >= 0 || int32_t(now - mpuMuteUntil) < 0) {
    shockStreak = 0;
    return;
  }

  if (deltaG >= SHOCK_G || maxGyro >= SHOCK_DPS) {
    if (shockStreak < 2) ++shockStreak;
    if (shockStreak >= 2) {
      bool baru = int32_t(alarmUntil - now) <= 0;
      alarmUntil = now + ALARM_HOLD_MS;
      if (deltaG > alarmPeakG) alarmPeakG = deltaG;
      if (baru) {
        Serial.printf("[MPU ALARM] Goyang terdeteksi! deltaG=%.2fg gyro=%.1f dps -> Buzzer ON\n",
                      deltaG, maxGyro);
      }
    }
  } else {
    shockStreak = 0;
  }
}

static void onKey(char k, const float cm[3]) {
  if (pinSlot >= 0) {
    if (k == '*') {
      if (pinLen > 0) pinBuf[--pinLen] = '\0';
      else cancelPin();
      return;
    }
    if (k == '#') {
      if (strcmp(pinBuf, TEST_PIN) == 0) {
        triggerRelay(uint8_t(pinSlot));
      } else {
        setTempMsg("PIN SALAH!", "Coba 1234 + #", 1500);
        cancelPin();
      }
      return;
    }
    if ((k >= '0' && k <= '9') || (k >= 'A' && k <= 'D')) {
      if (pinLen < 8) {
        pinBuf[pinLen++] = k;
        pinBuf[pinLen] = '\0';
      }
    }
    return;
  }

  if (k == '*') {
    allRelaysOff();
    stopAlarm();
    return;
  }
  if (k >= 'A' && k <= 'C') {
    triggerRelay(uint8_t(k - 'A'));
    return;
  }
  if (k >= '1' && k <= '3') {
    uint8_t slot = uint8_t(k - '1');
    if (cm[slot] >= 2.0f && cm[slot] < 10.0f) {
      pinSlot = slot;
      pinLen = 0;
      pinBuf[0] = '\0';
    } else if (cm[slot] >= 10.0f) {
      triggerRelay(slot);
    } else {
      setTempMsg("SENSOR JARAK", "Tidak terbaca!", 1500);
    }
  }
}

void setup() {
  for (uint8_t i = 0; i < 3; ++i) {
    digitalWrite(RELAY_PIN[i], HIGH);
    pinMode(RELAY_PIN[i], OUTPUT);
    digitalWrite(RELAY_PIN[i], HIGH);
    pinMode(ECHO_PIN[i], INPUT);
  }
  pinMode(TRIG_PIN, OUTPUT);
  digitalWrite(TRIG_PIN, LOW);

  pinMode(BUZZER_PIN, OUTPUT);
  buzzerSet(false);

  for (uint8_t i = 0; i < 4; ++i) {
    pinMode(ROWS[i], INPUT_PULLUP);
    pinMode(COLS[i], INPUT);
  }

  Serial.begin(115200);
  delay(500);

  recoverI2CBus(I2C_SDA, I2C_SCL);
  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setTimeOut(30);
  Wire.setClock(100000);

  scanI2CAndInitLcd();

  Serial.println("=== TES HC-SR04 + SOLENOID + MPU6050 + BUZZER + LCD ===");
  Serial.println("Tekan 1/2/3 (PIN: 1234# jika ada paket) atau A/B/C tes langsung.");
  Serial.printf("Buzzer di GPIO %u | Ambang goyang >= %.2fg / %.0f dps\n",
                BUZZER_PIN, SHOCK_G, SHOCK_DPS);
}

void loop() {
  static float cm[3] = {-1, -1, -1};
  static uint8_t sensorIdx = 0;
  static uint32_t sensorAt = 0;
  static uint32_t rescanAt = 0;
  static uint32_t logAt = 0;
  static char lastKey = 0;
  static uint32_t keyDebounceAt = 0;

  uint32_t now = millis();

  if ((lcd == nullptr || mpuAddr == 0) && uint32_t(now - rescanAt) >= 2000) {
    rescanAt = now;
    scanI2CAndInitLcd();
  }

  if (activeSlot >= 0 && uint32_t(now - relayAt) >= PULSE_MS) {
    Serial.printf("[RELAY OFF] Loker %d (%s) selesai.\n", activeSlot + 1, POS[activeSlot]);
    allRelaysOff();
  }

  char k = scanKeypadOnce();
  if (k != lastKey && uint32_t(now - keyDebounceAt) >= 40) {
    keyDebounceAt = now;
    lastKey = k;
    if (k != 0) onKey(k, cm);
  }

  if (uint32_t(now - sensorAt) >= 70) {
    sensorAt = now;
    cm[sensorIdx] = readCm(ECHO_PIN[sensorIdx]);
    sensorIdx = (sensorIdx + 1) % 3;
  }

  pollMpu(now);

  bool alarmActive = (int32_t(alarmUntil - now) > 0);
  if (alarmActive) {
    buzzerSet(((now / 180) % 2) == 0);
  } else {
    if (alarmPeakG > 0.0f) alarmPeakG = 0.0f;
    buzzerSet(false);
  }

  char l1[17], l2[17];
  if (activeSlot >= 0) {
    snprintf(l1, sizeof(l1), "SOLENOID %d ON !", activeSlot + 1);
    snprintf(l2, sizeof(l2), "%s (5 detik)", POS[activeSlot]);
  } else if (alarmActive) {
    snprintf(l1, sizeof(l1), "AWAS! GOYANG !");
    snprintf(l2, sizeof(l2), "G:%4.2fg (*=OFF)", alarmPeakG);
  } else if (pinSlot >= 0) {
    char masked[17] = {};
    for (uint8_t i = 0; i < pinLen && i < 16; ++i) masked[i] = '*';
    snprintf(l1, sizeof(l1), "LKR%d PIN (1234#)", pinSlot + 1);
    snprintf(l2, sizeof(l2), "%s", pinLen ? masked : "Ketik PIN + #");
  } else if (int32_t(msgUntil - now) > 0) {
    snprintf(l1, sizeof(l1), "%s", msg1);
    snprintf(l2, sizeof(l2), "%s", msg2);
  } else {
    const char* mpuTag = (mpuAddr == 0 || !mpuAwake) ? "ERR" : (mpuCalDone ? "OK " : "CAL");
    snprintf(l1, sizeof(l1), "JARAK   MPU:%s", mpuTag);
    snprintf(l2, sizeof(l2), "1:%2.0f  2:%2.0f  3:%2.0f", cm[0], cm[1], cm[2]);
  }
  lcdShow(l1, l2);

  if (uint32_t(now - logAt) >= 500) {
    logAt = now;
    Serial.printf("Jarak: 1=%.1f 2=%.1f 3=%.1f | MPU(%s): dG=%.2fg gy=%.1f | Relay=%s | Buzzer=%s\n",
                  cm[0], cm[1], cm[2],
                  mpuAwake ? "OK" : "ERR", mpuLastDelta, mpuLastGyro,
                  activeSlot >= 0 ? POS[activeSlot] : "OFF",
                  alarmActive ? "ON" : "OFF");
  }

  delay(5);
}
