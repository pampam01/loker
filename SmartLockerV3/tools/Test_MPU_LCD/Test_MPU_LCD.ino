/*
  Test_MPU_LCD.ino — Uji & Diagnosa MPU6050 + LCD I2C 16x2
  Pinout:
  - SDA = GPIO 21
  - SCL = GPIO 22
  - LCD = Otomatis scan alamat PCF8574 (0x20-0x27, 0x38-0x3F)
  - MPU6050 = 0x68 (atau 0x69 jika AD0 ke 3.3V)
  Serial Monitor: 115200 baud
*/
#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

constexpr uint8_t I2C_SDA   = 21;
constexpr uint8_t I2C_SCL   = 22;
constexpr float   SHOCK_G   = 0.09f;
constexpr float   SHOCK_DPS = 45.0f;

LiquidCrystal_I2C* lcd = nullptr;
uint8_t g_lcdAddr = 0;
uint8_t g_mpuAddr = 0;

// Bebaskan bus I2C jika slave menahan SDA LOW setelah reset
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
    // STOP condition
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

static void lcdShow(const char* a, const char* b) {
  if (!lcd) return;
  static char prev1[17] = {}, prev2[17] = {};
  char l1[17], l2[17];
  snprintf(l1, sizeof(l1), "%-16.16s", a ? a : "");
  snprintf(l2, sizeof(l2), "%-16.16s", b ? b : "");

  if (strcmp(l1, prev1) != 0) {
    lcd->setCursor(0, 0);
    lcd->print(l1);
    memcpy(prev1, l1, 17);
  }
  if (strcmp(l2, prev2) != 0) {
    lcd->setCursor(0, 1);
    lcd->print(l2);
    memcpy(prev2, l2, 17);
  }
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

  g_mpuAddr = foundMpu;
  if (foundLcd != 0 && lcd == nullptr) {
    g_lcdAddr = foundLcd;
    lcd = new LiquidCrystal_I2C(g_lcdAddr, 16, 2);
    lcd->init();
    Wire.setTimeOut(30);
    Wire.setClock(100000);
    lcd->backlight();
    lcdShow("TES MPU6050", "LCD OK!");
    Serial.printf("[LCD] Inisialisasi sukses di alamat 0x%02X\n", g_lcdAddr);
  } else if (foundLcd == 0) {
    Serial.println("[LCD] TIDAK TERDETEKSI! Cek kabel VCC 5V, GND, SDA=21, SCL=22.");
  }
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

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n=== TES MPU6050 + LCD I2C ===");

  recoverI2CBus(I2C_SDA, I2C_SCL);
  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setTimeOut(30);
  Wire.setClock(100000);

  scanI2CAndInitLcd();
}

void loop() {
  static bool awake = false;
  static uint32_t rescanAt = 0;
  static uint32_t retryAt = 0;
  static float peakG = 0.0f;
  static float peakDps = 0.0f;
  static uint32_t peakAt = 0;
  static uint32_t printAt = 0;

  uint32_t now = millis();

  // Jika LCD atau MPU belum ditemukan saat boot, scan ulang tiap 2 detik
  if ((lcd == nullptr || g_mpuAddr == 0) && uint32_t(now - rescanAt) >= 2000) {
    rescanAt = now;
    scanI2CAndInitLcd();
  }

  if (g_mpuAddr == 0) {
    lcdShow("ERR: MPU6050", "Tidak ada 0x68");
    delay(50);
    return;
  }

  if (!awake) {
    if (uint32_t(now - retryAt) >= 1000) {
      retryAt = now;
      awake = mpuWrite(g_mpuAddr, 0x6B, 0x00) &&
              mpuWrite(g_mpuAddr, 0x1B, 0x00) &&
              mpuWrite(g_mpuAddr, 0x1C, 0x00);
      if (!awake) {
        lcdShow("ERR: WAKE MPU", "Cek kabel MPU");
        Serial.printf("[MPU] Gagal bangun di 0x%02X\n", g_mpuAddr);
      }
    }
    delay(20);
    return;
  }

  Wire.beginTransmission(g_mpuAddr);
  Wire.write(0x3B);
  if (Wire.endTransmission(true) != 0 ||
      Wire.requestFrom(g_mpuAddr, uint8_t(14), uint8_t(true)) != 14) {
    awake = false;
    lcdShow("ERR: BACA MPU", "Koneksi putus");
    delay(50);
    return;
  }

  float ax = readWord() / 16384.0f;
  float ay = readWord() / 16384.0f;
  float az = readWord() / 16384.0f;
  readWord(); // Suhu
  float gx = readWord() / 131.0f;
  float gy = readWord() / 131.0f;
  float gz = readWord() / 131.0f;

  float totalG = sqrtf(ax * ax + ay * ay + az * az);
  float deltaG = fabsf(totalG - 1.0f);
  float maxDps = fmaxf(fabsf(gx), fmaxf(fabsf(gy), fabsf(gz)));

  bool windowExpired = uint32_t(now - peakAt) >= 2000;
  if (windowExpired) {
    peakG = deltaG;
    peakDps = maxDps;
    peakAt = now;
  } else {
    if (deltaG >= peakG) peakG = deltaG;
    if (maxDps >= peakDps) peakDps = maxDps;
  }

  bool shock = (peakG >= SHOCK_G || peakDps >= SHOCK_DPS);
  char beat = ((now / 500) % 2 == 0) ? '.' : ' ';

  char l1[17], l2[17];
  snprintf(l1, sizeof(l1), "GETAR:%4.2fg %s", deltaG, shock ? "!" : "AMAN");
  snprintf(l2, sizeof(l2), "PK:%4.2fg G:%3.0f%c", peakG, peakDps, beat);
  lcdShow(l1, l2);

  if (uint32_t(now - printAt) >= 300) {
    printAt = now;
    Serial.printf("MPU(0x%02X) deltaG=%.2fg (Peak=%.2fg) | gyro=%.1f dps | A=(%.2f,%.2f,%.2f) | %s\n",
                  g_mpuAddr, deltaG, peakG, maxDps, ax, ay, az, shock ? "GUNCANGAN!" : "AMAN");
  }

  delay(40);
}
