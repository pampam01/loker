#include "KeypadUiService.h"
#include "Config.h"
#include "LockerCore.h"
#include "SharedState.h"
#include <Arduino.h>
#include <LiquidCrystal_I2C.h>
#include <Wire.h>
#include <stdio.h>
#include <string.h>

namespace app {

static LiquidCrystal_I2C* g_lcd = nullptr;
static uint8_t  g_lcdAddr        = 0;
static bool     g_lcdForce       = false;
static bool     g_alarmMuted     = false;
static uint32_t g_alarmStartedAt = 0;

static void buzzerSet(bool on) {
  static bool prevOn = false;
  if (on == prevOn) return;
  prevOn = on;
  if (cfg::BUZZER_PASSIVE) {
    if (on) {
      tone(cfg::BUZZER, 2000);
    } else {
      noTone(cfg::BUZZER);
      digitalWrite(cfg::BUZZER, LOW);
    }
  } else {
    digitalWrite(cfg::BUZZER, on ? HIGH : LOW);
  }
}

static int      g_selected = -1;
static char     g_entry[9] = {};
static uint8_t  g_len      = 0;
static uint32_t g_seq      = 0;
static uint32_t g_pending  = 0;
static uint32_t g_pendingAt = 0;
static uint32_t g_lastKey  = 0;
static uint32_t g_noticeAt = 0;
static uint32_t g_noticeMs = 0;
static char     g_notice1[17] = {};
static char     g_notice2[17] = {};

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

static void lcdPulse4(uint8_t nib) {
  uint8_t data = (nib & 0xF0) | LCD_BACKLIGHT;
  Wire.beginTransmission(g_lcdAddr);
  Wire.write(data | En);
  Wire.endTransmission();
  delayMicroseconds(1);
  Wire.beginTransmission(g_lcdAddr);
  Wire.write(data & ~En);
  Wire.endTransmission();
  delayMicroseconds(50);
}

// Sinkronisasi ulang mode 4-bit HD44780 (~12 ms) pasca spike solenoid tanpa mematikan backlight
static void fastLcdResync() {
  if (!g_lcd || g_lcdAddr == 0) return;
  Wire.beginTransmission(g_lcdAddr);
  if (Wire.endTransmission() != 0) {
    Wire.end();
    recoverI2CBus(cfg::I2C_SDA, cfg::I2C_SCL);
    Wire.begin(cfg::I2C_SDA, cfg::I2C_SCL);
    Wire.setTimeOut(30);
    Wire.setClock(100000);
  }
  lcdPulse4(0x30); delayMicroseconds(4500);
  lcdPulse4(0x30); delayMicroseconds(4500);
  lcdPulse4(0x30); delayMicroseconds(150);
  lcdPulse4(0x20);
  g_lcd->command(LCD_FUNCTIONSET | LCD_4BITMODE | LCD_2LINE | LCD_5x8DOTS);
  g_lcd->display();
  g_lcd->leftToRight();
  g_lcd->backlight();
  g_lcd->clear();
  g_lcdForce = true;
}

static void tryScanInitLcd() {
  if (g_lcd != nullptr) return;
  uint8_t foundAddr = 0;
  Serial.print("[I2C] Scan (SDA=21, SCL=22): ");
  for (uint8_t addr = 1; addr < 127; ++addr) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      Serial.printf("0x%02X ", addr);
      if ((addr >= 0x20 && addr <= 0x27) || (addr >= 0x38 && addr <= 0x3F)) {
        if (foundAddr == 0) foundAddr = addr;
      }
    }
  }
  Serial.println(foundAddr ? "(LCD OK)" : "(LCD tidak ditemukan)");

  if (foundAddr != 0) {
    g_lcdAddr = foundAddr;
    g_lcd = new LiquidCrystal_I2C(g_lcdAddr, cfg::LCD_COLS, cfg::LCD_ROWS);
    g_lcd->init();
    Wire.setTimeOut(30);
    Wire.setClock(100000);
    g_lcd->backlight();
    g_lcdForce = true;
  }
}

static void lcdPrintFixed(const char* a, const char* b) {
  if (!g_lcd) return;
  static char prev1[17] = {};
  static char prev2[17] = {};
  char l1[17], l2[17];
  snprintf(l1, sizeof(l1), "%-16.16s", a ? a : "");
  snprintf(l2, sizeof(l2), "%-16.16s", b ? b : "");

  if (g_lcdForce || strcmp(l1, prev1) != 0) {
    g_lcd->setCursor(0, 0);
    g_lcd->print(l1);
    memcpy(prev1, l1, 17);
  }
  if (g_lcdForce || strcmp(l2, prev2) != 0) {
    g_lcd->setCursor(0, 1);
    g_lcd->print(l2);
    memcpy(prev2, l2, 17);
  }
  g_lcdForce = false;
}

static void setNotice(const char* a, const char* b, uint32_t ms = 2500) {
  snprintf(g_notice1, sizeof(g_notice1), "%-16.16s", a);
  snprintf(g_notice2, sizeof(g_notice2), "%-16.16s", b);
  g_noticeAt = millis();
  g_noticeMs = ms;
}

static void clearEntry() {
  g_selected = -1;
  g_len = 0;
  memset(g_entry, 0, sizeof(g_entry));
}

static void submitCommand(uint8_t slot, bool owner) {
  InputCmd cmd{};
  if (++g_seq == 0) ++g_seq;
  cmd.id = g_seq;
  cmd.slot = slot;
  cmd.owner = owner;
  if (owner) memcpy(cmd.pin, g_entry, sizeof(cmd.pin));

  if (xQueueSend(inputQueue(), &cmd, 0) == pdTRUE) {
    g_pending = cmd.id;
    g_pendingAt = millis();
    clearEntry();
    setNotice("MEMPROSES...", "Tunggu sebentar", 1500);
  } else {
    setNotice("SISTEM SIBUK", "Coba lagi");
  }
  memset(cmd.pin, 0, sizeof(cmd.pin));
}

static void handleKey(char key) {
  g_lastKey = millis();
  if (g_pending) return;

  if (g_selected < 0) {
    if (key < '1' || key > '3') {
      setNotice("TEKAN 1, 2, 3", "Pilih nomor lkr", 1500);
      return;
    }
    uint8_t slot = uint8_t(key - '1');
    auto v = readShared().view[slot];
    if (!v.known) {
      setNotice("BELUM SIAP", "Cek sensor/NVS");
      return;
    }
    if (v.active) {
      g_selected = slot;
      g_len = 0;
      memset(g_entry, 0, sizeof(g_entry));
      g_noticeMs = 0;
      Serial.printf("[%s] Mode PIN aktif. Masukkan 8 karakter lalu #.\n", cfg::POS[slot]);
    } else {
      submitCommand(slot, false);
    }
    return;
  }

  if (key == '#') {
    if (g_len != 8) {
      setNotice("PIN KURANG!", "Harus 8 karakter", 1800);
      return;
    }
    submitCommand(uint8_t(g_selected), true);
  } else if (((key >= '0' && key <= '9') || (key >= 'A' && key <= 'D')) && g_len < 8) {
    g_entry[g_len++] = key;
    g_entry[g_len] = '\0';
    g_noticeMs = 0;
  }
}

static char scanMatrix() {
  char found = 0;
  uint8_t count = 0;

  for (uint8_t c = 0; c < 4; ++c) {
    digitalWrite(cfg::COLS[c], LOW);
    pinMode(cfg::COLS[c], OUTPUT);
    delayMicroseconds(5);

    for (uint8_t r = 0; r < 4; ++r) {
      if (digitalRead(cfg::ROWS[r]) == LOW) {
        found = cfg::KEYS[r][c];
        ++count;
      }
    }
    pinMode(cfg::COLS[c], INPUT);
  }
  return (count > 1) ? '!' : found;
}

static void pollKeypad() {
  static char lastRaw = 0, stable = 0;
  static uint32_t scanAt = 0, changedAt = 0, starAt = 0;
  static bool held = false, multiKey = false;

  uint32_t now = millis();
  if (!locker::elapsed(now, scanAt, 12)) return;
  scanAt = now;

  char raw = scanMatrix();
  if (raw == '!') {
    multiKey = true;
    stable = 0;
    return;
  }
  if (multiKey) {
    if (raw != 0) return;
    multiKey = false;
    lastRaw = 0;
    changedAt = now;
    return;
  }

  if (raw != lastRaw) {
    lastRaw = raw;
    changedAt = now;
  }

  if (raw != stable && locker::elapsed(now, changedAt, 30)) {
    if (stable == '*' && !held && !g_pending) {
      if (g_selected < 0) {
        g_alarmMuted = true; // Bisukan bunyi buzzer alarm saat idle
      } else if (g_len > 0) {
        g_entry[--g_len] = '\0';
      } else {
        clearEntry();
      }
    }
    stable = raw;
    if (stable == '*') {
      starAt = now;
      held = false;
      g_lastKey = now;
    } else if (stable != 0) {
      handleKey(stable);
      now = millis();
      g_lastKey = now;
    }
  }

  if (stable == '*' && !held && locker::elapsed(now, starAt, 1000)) {
    held = true;
    if (!g_pending) {
      clearEntry();
      setNotice("DIBATALKAN", "Pilih loker 1-3", 1500);
    }
  }

  if (g_selected >= 0 && !readShared().view[g_selected].active) {
    clearEntry();
  }

  if (g_selected >= 0 && locker::elapsed(now, g_lastKey, 60000)) {
    clearEntry();
    setNotice("WAKTU INPUT HBS", "Pilih loker lagi", 1800);
  }
}

static void processAcks() {
  AckMsg a{};
  while (xQueueReceive(ackQueue(), &a, 0) == pdTRUE) {
    if (a.id != g_pending) continue;
    g_pending = 0;
    char l2[17];
    switch (a.result) {
      case locker::Result::OK:
        snprintf(l2, sizeof(l2), "%s Buka 10 dtk", cfg::POS[a.slot]);
        setNotice("SILAKAN BUKA !", l2, 3000);
        break;
      case locker::Result::BUSY:
        setNotice("LOKER SIBUK", "Tunggu sebentar", 2200);
        break;
      case locker::Result::LOCKOUT:
        setNotice("TERKUNCI 60 DTK", "Salah PIN 5 kali", 3000);
        break;
      case locker::Result::INVALID_PIN: {
        auto v = readShared().view[a.slot];
        snprintf(l2, sizeof(l2), "Sisa coba: %u/5", unsigned(5 - (v.failures % 5)));
        setNotice("PIN SALAH !", l2, 2500);
        break;
      }
      case locker::Result::OLD_PIN:
      case locker::Result::TX_MISMATCH:
        setNotice("PIN SUDAH HABIS", "Cek PIN baru Web", 2500);
        break;
      case locker::Result::NO_PIN:
        setNotice("PIN BELUM SIAP", "Cek Web penghuni", 2500);
        break;
      case locker::Result::NETWORK_ERROR:
      case locker::Result::STALE:
        setNotice("GAGAL KE SERVER", "Cek Wi-Fi/Auth", 2500);
        break;
      case locker::Result::SENSOR_INVALID:
        setNotice("CEK PINTU/JARAK", "Pastikan tertutup", 2500);
        break;
      case locker::Result::STORAGE_ERROR:
        setNotice("ERR: MEMORI NVS", "Restart ESP32", 3000);
        break;
      default:
        setNotice("AKSES DITOLAK", "Cek status loker", 2500);
        break;
    }
  }

  if (g_pending && locker::elapsed(millis(), g_pendingAt, locker::AUTH_TIMEOUT_MS + 2500)) {
    g_pending = 0;
    setNotice("WAKTU HABIS", "Server lambat", 2500);
  }
}

static void renderLcd() {
  static uint32_t lastDraw = 0;
  static uint32_t rescanAt = 0;
  static uint8_t  prevRelayMask = 0;
  static bool     resyncPending = false;
  static uint32_t resyncAt = 0;
  uint32_t now = millis();

  if (g_lcd == nullptr && locker::elapsed(now, rescanAt, 2000)) {
    rescanAt = now;
    tryScanInitLcd();
  }

  static bool prevAnyAlarm = false;
  SharedSnapshot ss = readShared();
  bool anyAlarm = (ss.view[0].state == locker::State::GANGGUAN) ||
                  (ss.view[1].state == locker::State::GANGGUAN) ||
                  (ss.view[2].state == locker::State::GANGGUAN);
  if (anyAlarm && !prevAnyAlarm) {
    g_alarmStartedAt = now;
    g_alarmMuted = false;
  } else if (!anyAlarm) {
    g_alarmMuted = false;
  }
  prevAnyAlarm = anyAlarm;
  // Batasi bunyi buzzer maks 15 detik per insiden agar tidak bising terus-terusan jika paket bergeser
  bool beepWindow = anyAlarm && !g_alarmMuted && !locker::elapsed(now, g_alarmStartedAt, 15000);
  buzzerSet(beepWindow && (((now / 180) % 2) == 0));

  uint8_t relayMask = (ss.view[0].relay ? 1 : 0) |
                      (ss.view[1].relay ? 2 : 0) |
                      (ss.view[2].relay ? 4 : 0);
  if (relayMask != prevRelayMask) {
    prevRelayMask = relayMask;
    resyncPending = true;
    resyncAt = now + 50;
  }

  bool forceRedraw = false;
  if (resyncPending && int32_t(now - resyncAt) >= 0) {
    resyncPending = false;
    fastLcdResync();
    forceRedraw = true;
  }

  // Kunci tampilan LCD saat memproses atau mengetik PIN agar tidak berganti-ganti
  if (g_pending) {
    lcdPrintFixed("MEMPROSES PIN", "Tunggu hasil...");
    return;
  }
  if (g_noticeMs && !locker::elapsed(now, g_noticeAt, g_noticeMs)) {
    lcdPrintFixed(g_notice1, g_notice2);
    return;
  }
  if (g_selected >= 0) {
    char l1[17], l2[17];
    snprintf(l1, sizeof(l1), "LKR%d %-6s %u/8", g_selected + 1, cfg::POS[g_selected], unsigned(g_len));
    if (g_len > 0) {
      memset(l2, '*', g_len);
      l2[g_len] = '\0';
    } else {
      snprintf(l2, sizeof(l2), "Isi PIN lalu #");
    }
    lcdPrintFixed(l1, l2);
    return;
  }

  if (!forceRedraw && !locker::elapsed(now, lastDraw, 250)) return;
  lastDraw = now;

  // Cek gangguan & error perangkat keras setelah masa tenggang awal 4 detik
  char alarmStr[4] = {};
  uint8_t alarmIdx = 0;
  char openStr[4] = {};
  uint8_t openIdx = 0;

  for (uint8_t i = 0; i < 3; ++i) {
    if (ss.view[i].state == locker::State::GANGGUAN) alarmStr[alarmIdx++] = char('1' + i);
    if (ss.view[i].relay) openStr[openIdx++] = char('1' + i);
  }

  if (alarmIdx > 0) {
    char l2[17];
    snprintf(l2, sizeof(l2), "Cek Loker %s", alarmStr);
    lcdPrintFixed("AWAS: GANGGUAN!", l2);
    return;
  }

  if (openIdx > 0) {
    char l2[17];
    snprintf(l2, sizeof(l2), "Loker %s (10 dtk)", openStr);
    lcdPrintFixed("LOKER TERBUKA !", l2);
    return;
  }

  // Tampilkan error sensor bergantian dengan status loker tiap 2.5 dtk agar layar tidak terkunci di pesan error
  if (now > 4000 && ((now / 2500) % 2 == 1)) {
    char errDist[4] = {};
    uint8_t ed = 0;
    char errDoor[4] = {};
    uint8_t em = 0;
    for (uint8_t i = 0; i < 3; ++i) {
      if (ss.sensor[i].package < 0 || locker::elapsed(now, ss.sensor[i].sampleAt, locker::SENSOR_STALE_MS)) {
        errDist[ed++] = char('1' + i);
      }
      if (!ss.sensor[i].doorValid || locker::elapsed(now, ss.sensor[i].doorAt, locker::SENSOR_STALE_MS)) {
        errDoor[em++] = char('1' + i);
      }
    }
    if (ed > 0) {
      char l2[17];
      snprintf(l2, sizeof(l2), "Cek HC Loker %s", errDist);
      lcdPrintFixed("ERR: SENSOR JARK", l2);
      return;
    }
    if (em > 0) {
      char l2[17];
      snprintf(l2, sizeof(l2), "Cek Magnet %s", errDoor);
      lcdPrintFixed("ERR: PINTU", l2);
      return;
    }
    if (!ss.mpu.ready || locker::elapsed(now, ss.mpu.sampledAt, 1500)) {
      lcdPrintFixed("ERR: MPU6050", "Cek I2C 21/22");
      return;
    }
  }

  // Halaman normal bergantian setiap 3 detik: Status Loker -> Jarak 3 Sensor -> Getaran MPU
  uint8_t page = (now / 3000) % 3;
  char l1[17], l2[17];
  if (page == 0) {
    char header[17];
    if (ss.netOnline && ss.authReady) {
      snprintf(header, sizeof(header), "PILIH LOKER 1-3");
    } else if (now < 15000) {
      snprintf(header, sizeof(header), ss.netOnline ? "SINKRON SERVER.." : "MENYAMBUNG WIFI");
    } else if (!ss.netOnline) {
      snprintf(header, sizeof(header), "WIFI OFFLINE");
    } else if (ss.lastHttp == -1103) {
      snprintf(header, sizeof(header), "TUNGGU JAM NTP");
    } else {
      snprintf(header, sizeof(header), "AUTH ERR:%d", ss.lastHttp);
    }
    snprintf(l2, sizeof(l2), "1%s  2%s  3%s",
             locker::stateShort(ss.view[0].state),
             locker::stateShort(ss.view[1].state),
             locker::stateShort(ss.view[2].state));
    lcdPrintFixed(header, l2);
  } else if (page == 1) {
    snprintf(l2, sizeof(l2), "1:%2.0f  2:%2.0f  3:%2.0f",
             ss.sensor[0].distanceCm, ss.sensor[1].distanceCm, ss.sensor[2].distanceCm);
    lcdPrintFixed("JARAK PAKET(cm)", l2);
  } else {
    bool shock = (ss.mpu.peakDeltaG >= cfg::SHOCK_G);
    snprintf(l1, sizeof(l1), "GETAR:%4.2fg %s", ss.mpu.deltaG, shock ? "!" : "AMAN");
    snprintf(l2, sizeof(l2), "PEAK:%4.2fg /%.2f", ss.mpu.peakDeltaG, cfg::SHOCK_G);
    lcdPrintFixed(l1, l2);
  }
}

void KeypadUiService::init() {
  pinMode(cfg::BUZZER, OUTPUT);
  digitalWrite(cfg::BUZZER, LOW);

  for (uint8_t i = 0; i < 4; ++i) {
    pinMode(cfg::ROWS[i], INPUT_PULLUP);
    pinMode(cfg::COLS[i], INPUT);
  }

  tryScanInitLcd();
  if (g_lcd != nullptr) {
    lcdPrintFixed("SISTEM LOKER V3", "Menyiapkan...");
  }
}

void KeypadUiService::poll() {
  pollKeypad();
  processAcks();
  renderLcd();
}

void KeypadUiService::showFatal(const char* line1, const char* line2) {
  lcdPrintFixed(line1, line2);
}

} // namespace app
