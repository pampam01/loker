#include "../firmware/SmartLockerV3/LockerCore.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace locker;

static unsigned g_tests = 0;
#define CHECK(expr)                                                            \
  do {                                                                         \
    ++g_tests;                                                                 \
    if (!(expr)) {                                                             \
      std::fprintf(stderr, "FAIL #%u line %d: %s\n", g_tests, __LINE__, #expr);\
      std::exit(1);                                                            \
    }                                                                          \
    std::printf("PASS %02u: %s\n", g_tests, #expr);                            \
  } while (0)

static Sensor makeSensor(int8_t pkg, bool closed, uint32_t now) {
  Sensor s;
  s.package = pkg;
  s.distanceCm = (pkg == 1) ? 7.0f : 16.0f;
  s.closed = closed;
  s.doorValid = true;
  s.sampleAt = now;
  s.doorAt = now;
  return s;
}

int main() {
  // 1. Validasi PIN basis 14 (0-9, A-D) dan generator PIN ESP32
  CHECK(validPin("27D4A1C8"));
  CHECK(validPin("B564009D"));
  CHECK(!validPin("27D4E1C8")); // 'E' bukan basis 14
  CHECK(!validPin("1234567"));
  CHECK(!validPin("123456789"));
  CHECK(!validPin(nullptr));
  CHECK(samePin("4D1C68C2", "4D1C68C2"));
  CHECK(!samePin("4D1C68C2", "4D1C68C3"));

  static uint32_t seed = 12345;
  auto mockRng = []() -> uint32_t {
    seed = seed * 1664525u + 1013904223u;
    return seed;
  };
  char gen1[9] = {}, gen2[9] = {};
  CHECK(generatePin("27D4", mockRng, gen1, nullptr));
  CHECK(validPin(gen1));
  CHECK(std::strncmp(gen1, "27D4", 4) == 0);
  CHECK(generatePin("27D4", mockRng, gen2, gen1));
  CHECK(!samePin(gen1, gen2));

  // 2. Validasi Transaction ID & Record
  CHECK(validTxId("tx_akun_01_1765500000_A1B2"));
  CHECK(!validTxId(""));
  CHECK(!validTxId("bad tx/id"));
  Record r{};
  CHECK(validRecord(r));
  r.failures = 5; // Maksimum failures tersimpan = 4 (ke-5 menjadi blocked=1)
  CHECK(!validRecord(r));

  // 3. Rollover-safe millis() elapsed & relayDue
  CHECK(!elapsed(0x00000010u, 0xFFFFFFF0u, 33));
  CHECK(elapsed(0x00000010u, 0xFFFFFFF0u, 32));
  Context ctx;
  ctx.storageOK = true;
  ctx.relay = true;
  ctx.relayAt = 0xFFFFFFF0u;
  CHECK(!relayDue(ctx, 0x00000010u));
  CHECK(relayDue(ctx, 0x00002700u));
  ctx.relay = false;

  // 4. Filter jarak hysteresis (<10 masuk, >=11 keluar, 3 sampel)
  DistanceFilter f;
  f.feed(8.0f, 10.0f, 11.0f); CHECK(f.value == -1);
  f.feed(8.0f, 10.0f, 11.0f); CHECK(f.value == -1);
  f.feed(8.0f, 10.0f, 11.0f); CHECK(f.value == 1);
  f.feed(10.5f, 10.0f, 11.0f); CHECK(f.value == 1); // Zona hysteresis dipertahankan
  f.feed(15.0f, 10.0f, 11.0f); CHECK(f.value == -1);
  f.feed(15.0f, 10.0f, 11.0f);
  f.feed(15.0f, 10.0f, 11.0f); CHECK(f.value == 0);
  f.feed(-1.0f, 10.0f, 11.0f); CHECK(f.value == -1);

  // Zona deadband saat boot (value == -1) tidak boleh nyangkut di -1
  DistanceFilter fBoot;
  fBoot.feed(10.5f, 10.0f, 11.0f);
  fBoot.feed(10.5f, 10.0f, 11.0f);
  fBoot.feed(10.5f, 10.0f, 11.0f);
  CHECK(fBoot.value == 0);

  // 5. Akses kurir offline pada state KOSONG vs penolakan saat sensor invalid/terisi
  uint32_t now = 10000;
  Sensor emptyClosed = makeSensor(0, true, now);
  Sensor fullClosed  = makeSensor(1, true, now);
  ctx.state = State::KOSONG;
  CHECK(canCourierOpen(ctx, emptyClosed, now) == Result::OK);
  CHECK(canCourierOpen(ctx, fullClosed, now) == Result::SENSOR_INVALID);
  CHECK(canCourierOpen(ctx, makeSensor(-1, true, now), now) == Result::SENSOR_INVALID);
  CHECK(canCourierOpen(ctx, makeSensor(0, false, now), now) == Result::SENSOR_INVALID);
  CHECK(canCourierOpen(ctx, emptyClosed, now + 1500) == Result::SENSOR_INVALID); // Stale

  // 6. Akses pemilik pada TERISI_TERKUNCI & GANGGUAN + anti-replay + tx mismatch + lockout
  ctx.rec.active = 1;
  std::snprintf(ctx.rec.txId, sizeof(ctx.rec.txId), "tx_100");
  ctx.state = State::TERISI_TERKUNCI;
  CHECK(canCourierOpen(ctx, emptyClosed, now) == Result::STATE_REJECTED);
  CHECK(canOwnerRequest(ctx, fullClosed, now) == Result::OK);
  CHECK(verifyOwnerPin(ctx, "4D1C68C2", "4D1C68C2", "tx_100") == Result::OK);
  CHECK(verifyOwnerPin(ctx, "4D1C68C3", "4D1C68C2", "tx_100") == Result::INVALID_PIN);
  CHECK(verifyOwnerPin(ctx, "4D1C68C2", "", "tx_100") == Result::NO_PIN);

  // PIN lama & TX lama ditolak
  std::memcpy(ctx.rec.usedPin, "4D1C68C2", 9);
  std::snprintf(ctx.rec.usedTxId, sizeof(ctx.rec.usedTxId), "tx_99");
  CHECK(verifyOwnerPin(ctx, "4D1C68C2", "4D1C68C2", "tx_100") == Result::OLD_PIN);
  CHECK(verifyOwnerPin(ctx, "27D41111", "27D41111", "tx_99") == Result::TX_MISMATCH);

  // Lockout 60 detik
  ctx.rec.blocked = 1;
  ctx.blockAt = now;
  CHECK(canOwnerRequest(ctx, fullClosed, now + 1000) == Result::LOCKOUT);
  CHECK(isLockedOut(ctx, now + 59999));
  CHECK(!isLockedOut(ctx, now + 60000));
  ctx.rec.blocked = 0;

  // Pemilik tetap bisa membuka saat state GANGGUAN atau saat loker kosong/pintu terganggu
  ctx.state = State::GANGGUAN;
  CHECK(canOwnerRequest(ctx, fullClosed, now) == Result::OK);
  CHECK(canOwnerRequest(ctx, makeSensor(0, false, now), now) == Result::OK);

  // 7. Verifikasi 3 syarat penyelesaian transaksi pengambilan
  ctx.state = State::AKSES_SAH;
  ctx.relay = true;
  ctx.relayAt = now;
  ctx.doorSeen = false;
  ctx.packageSeen = true;
  observeDoor(ctx, fullClosed, now);
  CHECK(!pickupComplete(ctx, emptyClosed, now)); // Relay masih ON

  // Pintu dibuka, paket diambil, pintu ditutup kembali
  observeDoor(ctx, makeSensor(0, false, now + 1000), now + 1000);
  CHECK(ctx.doorSeen);
  observeDoor(ctx, makeSensor(0, true, now + 2000), now + 2000);
  ctx.relay = false;
  CHECK(!pickupComplete(ctx, makeSensor(0, true, now + 2999), now + 2999)); // Belum settle 1000ms
  CHECK(pickupComplete(ctx, makeSensor(0, true, now + 3000), now + 3000));  // 3 syarat terpenuhi!
  CHECK(!pickupComplete(ctx, makeSensor(1, true, now + 3000), now + 3000)); // Paket masih di dalam

  std::printf("\nTotal %u unit tests passed (host logic only).\n", g_tests);
  return 0;
}
