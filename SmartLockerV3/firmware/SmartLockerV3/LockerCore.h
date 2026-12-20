#pragma once
#include <stdint.h>
#include <string.h>

namespace locker {

constexpr uint32_t OPEN_MS          = 10000; // Durasi buka solenoid (10 detik)
constexpr uint32_t THERMAL_COOL_MS  = 1000;  // Jeda aman 1 detik antar pulsa solenoid
constexpr uint32_t LOCKOUT_MS       = 60000; // Jeda lockout setelah 5x PIN salah
constexpr uint32_t SETTLE_MS        = 1000;  // Stabilisasi sensor setelah pintu tertutup
constexpr uint32_t SHOCK_GRACE_MS   = 2000;  // Abaikan getaran tutup pintu selama 2 detik
constexpr uint32_t AUTH_TIMEOUT_MS  = 6000;  // Batas tunggu fallback jaringan verifikasi PIN
constexpr uint32_t SENSOR_STALE_MS  = 1500;  // Batas kesegaran pembacaan sensor
constexpr uint32_t RECORD_MAGIC     = 0x4C4B5634; // "LKV4" (V3 dengan activePin di NVS)

// Rollover-safe elapsed check untuk millis() 32-bit
inline bool elapsed(uint32_t now, uint32_t start, uint32_t ms) {
  return uint32_t(now - start) >= ms;
}

// Validasi 8 karakter basis 14 (0-9, A-D)
inline bool validPin(const char* p) {
  if (!p) return false;
  for (unsigned i = 0; i < 8; ++i) {
    char c = p[i];
    if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'D'))) {
      return false;
    }
  }
  return p[8] == '\0';
}

// Perbandingan constant-time untuk mencegah timing side-channel
inline bool samePin(const char* a, const char* b) {
  if (!a || !b) return false;
  uint8_t diff = 0;
  for (unsigned i = 0; i < 8; ++i) {
    diff |= uint8_t(a[i]) ^ uint8_t(b[i]);
  }
  return diff == 0;
}

// Membangkitkan PIN 8 karakter basis 14: 4 karakter prefix tetap + 4 karakter acak RNG
inline bool generatePin(const char* prefix, uint32_t (*rngFn)(),
                        char outPin[9], const char* avoidPin = nullptr) {
  static constexpr char kAlpha[15] = "0123456789ABCD";
  if (!prefix || strlen(prefix) != 4 || !rngFn || !outPin) return false;
  for (int i = 0; i < 4; ++i) {
    char c = prefix[i];
    if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'D'))) return false;
  }
  for (int attempt = 0; attempt < 16; ++attempt) {
    memcpy(outPin, prefix, 4);
    for (int i = 4; i < 8; ++i) {
      // Rejection sampling untuk menghindari modulo bias
      uint32_t r;
      do {
        r = rngFn();
      } while (r >= (0xFFFFFFFFu - (0xFFFFFFFFu % 14u)));
      outPin[i] = kAlpha[r % 14u];
    }
    outPin[8] = '\0';
    if (!avoidPin || !avoidPin[0] || !samePin(outPin, avoidPin)) {
      return true;
    }
  }
  return false;
}
// Validasi ID transaksi non-kosong aman (alfanumerik, '-', '_')
inline bool validTxId(const char* tx) {
  if (!tx || tx[0] == '\0') return false;
  size_t n = 0;
  while (tx[n] != '\0') {
    if (n >= 31) return false;
    char c = tx[n];
    bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
              (c >= 'a' && c <= 'z') || c == '_' || c == '-';
    if (!ok) return false;
    ++n;
  }
  return n > 0;
}

enum class State : uint8_t {
  RECOVERY = 0,
  KOSONG,
  PENERIMAAN,
  TERISI_TERKUNCI,
  AKSES_SAH,
  GANGGUAN
};

inline const char* stateName(State s) {
  switch (s) {
    case State::RECOVERY:        return "RECOVERY";
    case State::KOSONG:          return "KOSONG";
    case State::PENERIMAAN:      return "PENERIMAAN";
    case State::TERISI_TERKUNCI: return "TERISI_TERKUNCI";
    case State::AKSES_SAH:       return "AKSES_SAH";
    case State::GANGGUAN:        return "GANGGUAN";
    default:                     return "GANGGUAN";
  }
}

// Label singkat 3 huruf untuk LCD 16x2 agar mudah dibaca manusia
inline const char* stateShort(State s) {
  switch (s) {
    case State::RECOVERY:        return "INI";
    case State::KOSONG:          return "KOS";
    case State::PENERIMAAN:      return "TRM";
    case State::TERISI_TERKUNCI: return "ISI";
    case State::AKSES_SAH:       return "BUK";
    case State::GANGGUAN:        return "ERR";
    default:                     return "ERR";
  }
}

enum class Result : uint8_t {
  OK = 0,
  BUSY,
  STATE_REJECTED,
  SENSOR_INVALID,
  LOCKOUT,
  INVALID_PIN,
  STALE,
  STORAGE_ERROR,
  NETWORK_ERROR,
  NO_PIN,
  OLD_PIN,
  TX_MISMATCH
};

inline const char* resultName(Result r) {
  switch (r) {
    case Result::OK:             return "OK";
    case Result::BUSY:           return "BUSY";
    case Result::STATE_REJECTED: return "STATE_REJECTED";
    case Result::SENSOR_INVALID: return "SENSOR_INVALID";
    case Result::LOCKOUT:        return "LOCKOUT";
    case Result::INVALID_PIN:    return "INVALID_PIN";
    case Result::STALE:          return "STALE";
    case Result::STORAGE_ERROR:  return "STORAGE_ERROR";
    case Result::NETWORK_ERROR:  return "NETWORK_ERROR";
    case Result::NO_PIN:         return "NO_PIN";
    case Result::OLD_PIN:        return "OLD_PIN";
    case Result::TX_MISMATCH:    return "TX_MISMATCH";
    default:                     return "UNKNOWN";
  }
}

// Record persisten per loker di NVS (ukuran tetap, tanpa alokasi dinamis)
struct Record {
  uint32_t magic = RECORD_MAGIC;
  uint8_t  reserved = 0;   // 1 saat kurir membuka loker kosong
  uint8_t  active = 0;     // 1 saat transaksi paket aktif
  uint8_t  failures = 0;   // Hitungan PIN salah berturut-turut (0..4)
  uint8_t  blocked = 0;    // 1 saat sedang dalam lockout 60 detik
  uint32_t eventSeq = 0;   // Event ID monotonik per loker
  uint32_t version = 0;    // Version state monotonik untuk Firebase sync
  char     txId[32] = {};  // Transaction ID aktif
  char     activePin[9] = {}; // PIN aktif untuk transaksi saat ini
  char     usedPin[9] = {};
  char     usedTxId[32] = {};
};

inline bool validRecord(const Record& r) {
  if (r.magic != RECORD_MAGIC) return false;
  if (r.reserved > 1 || r.active > 1 || r.blocked > 1 || r.failures > 4) return false;
  if (r.activePin[8] != '\0' || r.usedPin[8] != '\0') return false;
  if (r.activePin[0] != '\0' && !validPin(r.activePin)) return false;
  if (r.usedPin[0] != '\0' && !validPin(r.usedPin)) return false;
  if (r.txId[31] != '\0' || r.usedTxId[31] != '\0') return false;
  return true;
}

struct Sensor {
  int8_t   package = -1;     // -1=unknown, 0=kosong, 1=ada paket
  float    distanceCm = -1.0f;
  bool     doorValid = false;
  bool     closed = false;
  uint32_t sampleAt = 0;
  uint32_t doorAt = 0;
};

inline bool sensorFresh(const Sensor& s, uint32_t now) {
  return s.package >= 0 && !elapsed(now, s.sampleAt, SENSOR_STALE_MS) &&
         s.doorValid && !elapsed(now, s.doorAt, SENSOR_STALE_MS);
}

// Filter jarak 3 sampel berurutan dengan hysteresis (enter < leave)
struct DistanceFilter {
  int8_t  value = -1;
  int8_t  candidate = -1;
  uint8_t count = 0;

  void feed(float cm, float enterCm, float leaveCm) {
    if (!(cm >= 2.0f && cm <= 400.0f)) {
      value = -1;
      candidate = -1;
      count = 0;
      return;
    }
    int8_t next = (cm < enterCm) ? 1 : ((cm >= leaveCm) ? 0 : (value >= 0 ? value : 0));
    if (next < 0) {
      value = -1;
      candidate = -1;
      count = 0;
      return;
    }
    if (next != candidate) {
      candidate = next;
      count = 1;
    } else if (count < 3) {
      ++count;
    }
    if (count >= 3) {
      value = next;
    } else if (value != next) {
      value = -1;
    }
  }
};

struct Context {
  State    state = State::RECOVERY;
  Record   rec{};
  bool     storageOK = false;
  bool     relay = false;
  bool     doorSeen = false;
  bool     packageSeen = false;
  bool     authPending = false;
  uint32_t relayAt = 0;
  uint32_t relayEndedAt = 0;
  bool     pulsedOnce = false;
  uint32_t closeAt = 0;
  uint32_t blockAt = 0;
  uint32_t authAt = 0;
  uint32_t requestId = 0;
  uint32_t ackEventId = 0;
  Result   lastAckResult = Result::OK;
  bool     prevDoorValid = false;
  bool     prevClosed = false;
  bool     startedFromAlarm = false;
  char     authPin[9] = {};
};

inline bool isLockedOut(const Context& c, uint32_t now) {
  return c.rec.blocked && !elapsed(now, c.blockAt, LOCKOUT_MS);
}

inline bool thermalReady(const Context& c, uint32_t now) {
  return !c.pulsedOnce || elapsed(now, c.relayEndedAt, THERMAL_COOL_MS);
}

// Kurir boleh membuka loker KOSONG secara lokal (mendukung mode offline)
inline Result canCourierOpen(const Context& c, const Sensor& s, uint32_t now) {
  if (!c.storageOK) return Result::STORAGE_ERROR;
  if (c.relay || c.authPending || !thermalReady(c, now)) return Result::BUSY;
  if (c.state != State::KOSONG || c.rec.active || c.rec.reserved) return Result::STATE_REJECTED;
  if (!sensorFresh(s, now) || !s.closed || s.package != 0) return Result::SENSOR_INVALID;
  return Result::OK;
}

// Pemilik boleh mengajukan verifikasi PIN pada state TERISI_TERKUNCI atau GANGGUAN
// tanpa terhalang status pintu/sensor jarak agar pemilik sah selalu dapat membuka/memulihkan loker.
inline Result canOwnerRequest(const Context& c, const Sensor&, uint32_t now) {
  if (!c.storageOK) return Result::STORAGE_ERROR;
  if (c.relay || c.authPending || !thermalReady(c, now)) return Result::BUSY;
  if (!c.rec.active || (c.state != State::TERISI_TERKUNCI && c.state != State::GANGGUAN)) {
    return Result::STATE_REJECTED;
  }
  if (isLockedOut(c, now)) return Result::LOCKOUT;
  return Result::OK;
}

// Verifikasi PIN tunggal terhadap expectedPin & expectedTxId dari Firebase
inline Result verifyOwnerPin(const Context& c, const char* inputPin,
                             const char* expectedPin, const char* remoteTxId) {
  if (!validPin(expectedPin)) return Result::NO_PIN;
  if (!validPin(inputPin) || !samePin(inputPin, expectedPin)) return Result::INVALID_PIN;
  if (validPin(c.rec.usedPin) && samePin(inputPin, c.rec.usedPin)) return Result::OLD_PIN;
  if (validTxId(remoteTxId) && validTxId(c.rec.usedTxId) && strcmp(remoteTxId, c.rec.usedTxId) == 0) {
    return Result::TX_MISMATCH;
  }
  return Result::OK;
}

inline void observeDoor(Context& c, const Sensor& s, uint32_t now) {
  if (!s.doorValid || elapsed(now, s.doorAt, SENSOR_STALE_MS)) {
    c.prevDoorValid = false;
    return;
  }
  if (s.closed && (!c.prevDoorValid || !c.prevClosed)) {
    c.closeAt = now;
  }
  if (!s.closed && (c.state == State::AKSES_SAH || c.state == State::PENERIMAAN)) {
    c.doorSeen = true;
  }
  c.prevDoorValid = true;
  c.prevClosed = s.closed;
}

inline bool stableClosed(const Context& c, const Sensor& s, uint32_t now) {
  return sensorFresh(s, now) && s.closed && c.prevDoorValid && c.prevClosed &&
         elapsed(now, c.closeAt, SETTLE_MS);
}

// 3 syarat wajib penyelesaian transaksi pengambilan:
// (1) sesi AKSES_SAH aktif & pintu sempat dibuka, (2) paket sempat terlihat & kini keluar (0), (3) pintu tertutup stabil
inline bool pickupComplete(const Context& c, const Sensor& s, uint32_t now) {
  return c.state == State::AKSES_SAH && c.rec.active && c.doorSeen &&
         c.packageSeen && !c.relay && stableClosed(c, s, now) && s.package == 0;
}

inline bool relayDue(const Context& c, uint32_t now) {
  return c.relay && elapsed(now, c.relayAt, OPEN_MS);
}

} // namespace locker
