#include "StorageService.h"
#include <Arduino.h>
#include <Preferences.h>

namespace app {

static Preferences g_prefs;
static const char* const kKeys[3] = {"l1", "l2", "l3"};

void StorageService::initAll(locker::Context ctx[3]) {
  bool ok = g_prefs.begin("locker_v3", false);
  uint32_t now = millis();

  for (uint8_t i = 0; i < 3; ++i) {
    auto& c = ctx[i];
    c.storageOK = ok;
    if (!ok) {
      Serial.printf("[NVS] Gagal membuka namespace untuk L%u\n", i + 1);
      continue;
    }

    size_t len = g_prefs.getBytesLength(kKeys[i]);
    if (len == 0 && !g_prefs.isKey(kKeys[i])) {
      locker::Record fresh{};
      save(i, c, fresh);
    } else if (len != sizeof(locker::Record) ||
               g_prefs.getBytes(kKeys[i], &c.rec, sizeof(c.rec)) != sizeof(c.rec) ||
               !locker::validRecord(c.rec)) {
      // Jika format record versi lama/berbeda ukuran, migrasi bersih ke schema terbaru.
      locker::Record fresh{};
      c.rec = fresh;
      if (save(i, c, fresh)) {
        Serial.printf("[NVS] Record L%u dimigrasi ke schema V3 terbaru\n", i + 1);
      } else {
        c.storageOK = false;
        Serial.printf("[NVS] Gagal migrasi record L%u\n", i + 1);
      }
    } else {
      c.blockAt = now; // Pertahankan sisa lockout secara konservatif setelah restart.
    }
  }
}

bool StorageService::save(uint8_t slot, locker::Context& c, const locker::Record& next) {
  if (slot >= 3 || !c.storageOK) return false;
  if (g_prefs.putBytes(kKeys[slot], &next, sizeof(next)) != sizeof(next)) {
    c.storageOK = false;
    Serial.printf("[NVS] Gagal menulis L%u\n", slot + 1);
    return false;
  }
  c.rec = next;
  return true;
}

} // namespace app
