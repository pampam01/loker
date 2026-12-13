#pragma once
#include <stdint.h>

namespace cfg {

// Pemetaan GPIO (dipertahankan sama dengan perangkat keras fisik Fika Kos)
constexpr uint8_t RELAY[3]  = {32, 33, 23}; // Aktif LOW: IN1=ATAS, IN2=TENGAH, IN3=BAWAH
constexpr uint8_t MAGNET[3] = {14, 19, 13}; // MC-38 ke GND: LOW = pintu tertutup
constexpr uint8_t ECHO[3]   = {25, 27, 34}; // ECHO HC-SR04 (pembagi tegangan 5V->3.3V)
constexpr uint8_t TRIG      = 26;           // TRIG gabungan 3 HC-SR04

constexpr uint8_t I2C_SDA   = 21;
constexpr uint8_t I2C_SCL   = 22;
constexpr uint8_t MPU_ADDR  = 0x68;
constexpr uint8_t LCD_COLS  = 16;
constexpr uint8_t LCD_ROWS  = 2;
constexpr uint8_t BUZZER         = 12;    // Pin output tersisa (pastikan LOW saat boot)
constexpr bool    BUZZER_PASSIVE = false; // false = aktif HIGH, true = pasif (tone 2kHz)

constexpr uint8_t ROWS[4]   = {15, 2, 0, 4};  // Hindari menekan tombol saat boot (strapping)
constexpr uint8_t COLS[4]   = {16, 17, 5, 18};
constexpr char KEYS[4][4]   = {
  {'1', '2', '3', 'A'},
  {'4', '5', '6', 'B'},
  {'7', '8', '9', 'C'},
  {'*', '0', '#', 'D'}
};

// Identitas Loker & Penghuni (sesuai dokumen penelitian)
constexpr const char* ACCOUNT[3]    = {"akun_01", "akun_02", "akun_03"};
constexpr const char* POS[3]        = {"ATAS", "TENGAH", "BAWAH"};
constexpr const char* OWNER[3]      = {"Rudy", "Farhan", "Hengky"};
constexpr const char* PIN_PREFIX[3] = {"27D4", "B564", "2800"};

// Kalibrasi HC-SR04 (< ENTER = ada paket, >= LEAVE = kosong; 3 sampel berturut-turut)
constexpr float ENTER_CM[3] = {10.0f, 10.0f, 10.0f};
constexpr float LEAVE_CM[3] = {11.0f, 11.0f, 11.0f};

// Kalibrasi deteksi guncangan MPU6050 (hanya aktif saat state TERISI_TERKUNCI)
// Aman < 0.09g; >= 0.09g memicu state GANGGUAN (hasil kalibrasi perangkat).
constexpr float SHOCK_G   = 0.09f; // Delta |totalG - 1.0|
constexpr float SHOCK_DPS = 45.0f; // Kecepatan sudut giroskop (deg/s)

// Interval sinkronisasi & watchdog
constexpr uint32_t HEARTBEAT_MS     = 30000;
constexpr uint32_t WDT_TIMEOUT_SEC  = 15;
constexpr uint32_t DIAG_INTERVAL_MS = 30000;

} // namespace cfg
