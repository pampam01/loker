#include "ControlService.h"
#include "Config.h"
#include "LockerCore.h"
#include "SharedState.h"
#include "StorageService.h"
#include <Arduino.h>
#include <esp_random.h>
#include <esp_task_wdt.h>
#include <stdio.h>
#include <string.h>

namespace app {

static StorageService g_storage;
static locker::Context g_ctx[3];
static TaskHandle_t g_controlHandle = nullptr;

static void setRelayGpio(uint8_t slot, bool on) {
  digitalWrite(cfg::RELAY[slot], on ? LOW : HIGH);
}

static bool anyRelayActive() {
  for (const auto& c : g_ctx) {
    if (c.relay) return true;
  }
  return false;
}

static void recordEvent(uint8_t slot, locker::State next) {
  auto& c = g_ctx[slot];
  if (c.state != next) {
    Serial.printf("[FSM] L%u %s -> %s\n", slot + 1, locker::stateName(c.state), locker::stateName(next));
    c.state = next;
  }
  c.rec.eventSeq++;
  c.rec.version++;
}

static void sendAck(uint32_t reqId, uint8_t slot, locker::Result res, int http = 0) {
  g_ctx[slot].lastAckResult = res;
  g_ctx[slot].ackEventId = g_ctx[slot].rec.eventSeq;
  AckMsg msg{reqId, slot, res, http, g_ctx[slot].rec.eventSeq};
  if (xQueueSend(ackQueue(), &msg, 0) != pdTRUE) {
    Serial.println("[ACK] Antrean penuh");
  }
  Serial.printf("[ACCESS] id=%lu L%u %s HTTP=%d\n",
                (unsigned long)reqId, slot + 1, locker::resultName(res), http);
}

static void startRelayPulse(uint8_t slot, bool owner, uint32_t reqId, const SharedSnapshot& ss, int http = 0) {
  auto& c = g_ctx[slot];
  const uint32_t now = millis();
  c.startedFromAlarm = owner && (c.state == locker::State::GANGGUAN);
  c.doorSeen = false;
  c.packageSeen = owner && ss.sensor[slot].package == 1 &&
                  !locker::elapsed(now, ss.sensor[slot].sampleAt, locker::SENSOR_STALE_MS);

  recordEvent(slot, owner ? locker::State::AKSES_SAH : locker::State::PENERIMAAN);
  c.relayAt = now;
  c.relay = true;
  setRelayGpio(slot, true);
  Serial.printf("[RELAY] L%u ON id=%lu (%s)\n", slot + 1, (unsigned long)reqId, owner ? "PEMILIK" : "KURIR");
  sendAck(reqId, slot, locker::Result::OK, http);
}

static uint32_t hwRandom() {
  return esp_random();
}

static void assignNewTxAndPin(uint8_t slot, locker::Record& next) {
  if (!locker::validTxId(next.txId)) {
    snprintf(next.txId, sizeof(next.txId), "tx_akun_%02u_%lu",
             unsigned(slot + 1), (unsigned long)(next.eventSeq + 1));
  }
  if (!locker::validPin(next.activePin)) {
    locker::generatePin(cfg::PIN_PREFIX[slot], hwRandom, next.activePin, next.usedPin);
  }
}

static void publishAll(const SharedSnapshot& ss, uint32_t now) {
  View v[3];
  for (uint8_t i = 0; i < 3; ++i) {
    const auto& c = g_ctx[i];
    const auto& s = ss.sensor[i];
    v[i].state = c.state;
    v[i].active = (c.rec.active != 0);
    v[i].relay = c.relay;
    v[i].known = c.storageOK && (c.state != locker::State::RECOVERY);
    v[i].doorReady = s.doorValid && !locker::elapsed(now, s.doorAt, locker::SENSOR_STALE_MS);
    v[i].closed = s.closed;
    v[i].packageRaw = (!locker::elapsed(now, s.sampleAt, locker::SENSOR_STALE_MS)) ? s.package : -1;
    v[i].distanceCm = s.distanceCm;
    v[i].failures = c.rec.failures;
    v[i].version = c.rec.version;
    v[i].eventId = c.rec.eventSeq;
    v[i].ackRequestId = c.requestId;
    v[i].ackResult = c.lastAckResult;
    memcpy(v[i].txId, c.rec.txId, sizeof(v[i].txId));
    memcpy(v[i].activePin, c.rec.activePin, sizeof(v[i].activePin));
  }
  writeViews(v);
}

static void controlTask(void*) {
  esp_task_wdt_add(nullptr);
  g_storage.initAll(g_ctx);
  for (uint8_t i = 0; i < 3; ++i) {
    auto& c = g_ctx[i];
    if (c.storageOK && c.rec.active &&
        (!locker::validPin(c.rec.activePin) || !locker::validTxId(c.rec.txId))) {
      locker::Record next = c.rec;
      assignNewTxAndPin(i, next);
      g_storage.save(i, c, next);
    }
  }
  uint32_t alarmAt[3] = {};
  uint32_t emptySince[3] = {};
  bool     emptyTracking[3] = {};
  uint32_t lastRelayActivityAt = 0;

  for (;;) {
    esp_task_wdt_reset();
    SharedSnapshot ss = readShared();
    uint32_t now = millis();

    // Prioritas mutlak: matikan solenoid tepat 10 detik tanpa menunggu jaringan/NVS.
    for (uint8_t i = 0; i < 3; ++i) {
      auto& c = g_ctx[i];
      if (locker::relayDue(c, now)) {
        setRelayGpio(i, false);
        c.relay = false;
        c.relayEndedAt = now;
        c.pulsedOnce = true;
        lastRelayActivityAt = now;
        Serial.printf("[RELAY] L%u OFF timer 10 detik\n", i + 1);
      }
    }

    if (anyRelayActive()) {
      lastRelayActivityAt = now;
    }
    bool shockMuteAfterRelay = (lastRelayActivityAt != 0) && !locker::elapsed(now, lastRelayActivityAt, 1500);
    bool recentShock = !shockMuteAfterRelay && ss.mpu.shockValid && !locker::elapsed(now, ss.mpu.shockAt, 1000);

    for (uint8_t i = 0; i < 3; ++i) {
      auto& c = g_ctx[i];
      const auto& s = ss.sensor[i];
      locker::observeDoor(c, s, now);

      if (c.state == locker::State::AKSES_SAH && s.package == 1 &&
          !locker::elapsed(now, s.sampleAt, locker::SENSOR_STALE_MS)) {
        c.packageSeen = true;
      }

      if (!c.storageOK) {
        if (c.state != locker::State::GANGGUAN) {
          recordEvent(i, locker::State::GANGGUAN);
          alarmAt[i] = now;
        }
        continue;
      }

      if (c.authPending && locker::elapsed(now, c.authAt, locker::AUTH_TIMEOUT_MS)) {
        c.authPending = false;
        memset(c.authPin, 0, sizeof(c.authPin));
        sendAck(c.requestId, i, locker::Result::NETWORK_ERROR, -1002);
      }

      // Hindari penulisan flash/NVS selama ada solenoid yang menyala (mencegah brownout).
      if (anyRelayActive()) {
        if (c.state == locker::State::TERISI_TERKUNCI && s.doorValid &&
            !locker::elapsed(now, s.doorAt, locker::SENSOR_STALE_MS) && !s.closed) {
          recordEvent(i, locker::State::GANGGUAN);
          alarmAt[i] = now;
        }
        continue;
      }

      if (c.rec.blocked && !locker::isLockedOut(c, now)) {
        locker::Record next = c.rec;
        next.blocked = 0;
        next.failures = 0;
        next.version++;
        g_storage.save(i, c, next);
      }

      // Evaluasi transisi FSM per loker
      // Fallback 3 detik saat boot agar loker tidak pernah nyangkut di RECOVERY ("BELUM SIAP")
      if (c.state == locker::State::RECOVERY && (locker::stableClosed(c, s, now) || now >= 3000)) {
        bool doorShut = (!s.doorValid || s.closed);
        if (c.rec.active) {
          if (!locker::validPin(c.rec.activePin) || !locker::validTxId(c.rec.txId)) {
            locker::Record next = c.rec;
            assignNewTxAndPin(i, next);
            g_storage.save(i, c, next);
          }
          recordEvent(i, (s.package == 1 && doorShut) ? locker::State::TERISI_TERKUNCI : locker::State::GANGGUAN);
          if (c.state == locker::State::GANGGUAN) alarmAt[i] = now;
        } else if (s.package == 1) {
          locker::Record next = c.rec;
          next.active = 1;
          next.reserved = 0;
          assignNewTxAndPin(i, next);
          if (g_storage.save(i, c, next)) {
            recordEvent(i, doorShut ? locker::State::TERISI_TERKUNCI : locker::State::GANGGUAN);
            if (c.state == locker::State::GANGGUAN) alarmAt[i] = now;
          }
        } else if (c.rec.reserved) {
          locker::Record next = c.rec;
          next.reserved = 0;
          if (g_storage.save(i, c, next)) recordEvent(i, locker::State::KOSONG);
        } else {
          recordEvent(i, locker::State::KOSONG);
        }
      } else if (c.state == locker::State::PENERIMAAN && !c.relay && locker::stableClosed(c, s, now)) {
        locker::Record next = c.rec;
        next.reserved = 0;
        next.active = (s.package == 1) ? 1 : 0;
        if (next.active) {
          assignNewTxAndPin(i, next);
        } else {
          memset(next.txId, 0, sizeof(next.txId));
          memset(next.activePin, 0, sizeof(next.activePin));
        }
        if (g_storage.save(i, c, next)) {
          recordEvent(i, next.active ? locker::State::TERISI_TERKUNCI : locker::State::KOSONG);
        }
      } else if (c.state == locker::State::AKSES_SAH && !c.relay) {
        emptyTracking[i] = false;
        bool wasEmptyUnlock = (!c.packageSeen || c.startedFromAlarm);
        bool doorShutOrInvalid = (!s.doorValid || locker::elapsed(now, s.doorAt, locker::SENSOR_STALE_MS) || s.closed);

        // 1) Jika loker memang sudah kosong waktu dibuka pakai PIN: begitu relay selesai & pintu tertutup,
        //    langsung pulihkan ke KOSONG tanpa mempersulit (tidak wajib harus buka-tutup pintu lagi).
        // 2) Jika pengambilan paket normal: tunggu pintu tertutup stabil, lalu kosong -> KOSONG, masih isi -> TERISI_TERKUNCI.
        if (wasEmptyUnlock && doorShutOrInvalid && s.package != 1) {
          locker::Record next = c.rec;
          next.active = 0;
          next.reserved = 0;
          if (locker::validPin(c.authPin)) memcpy(next.usedPin, c.authPin, sizeof(next.usedPin));
          if (locker::validTxId(next.txId)) memcpy(next.usedTxId, next.txId, sizeof(next.usedTxId));
          memset(next.txId, 0, sizeof(next.txId));
          memset(next.activePin, 0, sizeof(next.activePin));
          if (g_storage.save(i, c, next)) {
            recordEvent(i, locker::State::KOSONG);
            Serial.printf("[TX] L%u loker kosong dipulihkan lewat PIN pemilik\n", i + 1);
          }
          c.startedFromAlarm = false;
          memset(c.authPin, 0, sizeof(c.authPin));
        } else if (locker::stableClosed(c, s, now)) {
          if (locker::pickupComplete(c, s, now) || s.package == 0) {
            locker::Record next = c.rec;
            next.active = 0;
            next.reserved = 0;
            if (locker::validPin(c.authPin)) memcpy(next.usedPin, c.authPin, sizeof(next.usedPin));
            if (locker::validTxId(next.txId)) memcpy(next.usedTxId, next.txId, sizeof(next.usedTxId));
            memset(next.txId, 0, sizeof(next.txId));
            memset(next.activePin, 0, sizeof(next.activePin));
            if (g_storage.save(i, c, next)) {
              recordEvent(i, locker::State::KOSONG);
              Serial.printf("[TX] L%u transaksi selesai terverifikasi\n", i + 1);
            }
          } else {
            // Pintu ditutup tetapi paket masih ada -> kembali TERISI_TERKUNCI (PIN tetap aktif!)
            recordEvent(i, locker::State::TERISI_TERKUNCI);
          }
          c.startedFromAlarm = false;
          memset(c.authPin, 0, sizeof(c.authPin));
        }
      } else if (c.state == locker::State::TERISI_TERKUNCI) {
        bool unauthorizedDoor = s.doorValid && !locker::elapsed(now, s.doorAt, locker::SENSOR_STALE_MS) && !s.closed;
        bool shockTrigger = recentShock && locker::elapsed(now, c.closeAt, locker::SHOCK_GRACE_MS);
        bool packageMissing = false;
        if (locker::stableClosed(c, s, now) && s.package == 0) {
          if (!emptyTracking[i]) {
            emptyTracking[i] = true;
            emptySince[i] = now;
          } else if (locker::elapsed(now, emptySince[i], 3000)) {
            packageMissing = true;
          }
        } else {
          emptyTracking[i] = false;
        }
        if (unauthorizedDoor || shockTrigger || packageMissing) {
          emptyTracking[i] = false;
          recordEvent(i, locker::State::GANGGUAN);
          alarmAt[i] = now;
          Serial.printf("[ALARM] L%u GANGGUAN (%s)\n", i + 1,
                        unauthorizedDoor ? "PINTU_PAKSA" : (packageMissing ? "PAKET_HILANG" : "GUNCANGAN"));
        }
      } else if (c.state == locker::State::GANGGUAN) {
        emptyTracking[i] = false;
        // Pemulihan aman setelah >= 5 detik pintu tertutup dan tanpa guncangan (transaksi tetap dipertahankan)
        if (!recentShock && locker::stableClosed(c, s, now) &&
            locker::elapsed(now, alarmAt[i], 5000)) {
          if (c.rec.active && s.package == 1) {
            recordEvent(i, locker::State::TERISI_TERKUNCI);
          } else if (!c.rec.active && s.package == 0) {
            recordEvent(i, locker::State::KOSONG);
          }
        }
      }
    }

    // Proses balasan otorisasi PIN dari NetworkTask
    AuthReply ar{};
    while (xQueueReceive(replyQueue(), &ar, 0) == pdTRUE) {
      ss = readShared();
      now = millis();
      if (ar.slot >= 3) {
        memset(ar.pin, 0, sizeof(ar.pin));
        continue;
      }
      auto& c = g_ctx[ar.slot];
      if (!c.authPending || ar.id != c.requestId) {
        memset(ar.pin, 0, sizeof(ar.pin));
        continue;
      }
      c.authPending = false;
      locker::Result res = locker::Result::OK;

      if (locker::elapsed(now, c.authAt, locker::AUTH_TIMEOUT_MS)) {
        res = locker::Result::STALE;
      } else if (ar.http != 200) {
        res = locker::Result::NETWORK_ERROR;
      } else if (anyRelayActive()) {
        res = locker::Result::BUSY;
      } else {
        res = locker::canOwnerRequest(c, ss.sensor[ar.slot], now);
        if (res == locker::Result::OK) {
          res = locker::verifyOwnerPin(c, c.authPin, ar.pin, ar.txId);
        }
      }

      if (res == locker::Result::INVALID_PIN) {
        locker::Record next = c.rec;
        if (++next.failures >= 5) {
          next.failures = 0;
          next.blocked = 1;
          c.blockAt = now;
          res = locker::Result::LOCKOUT;
        }
        next.version++;
        if (!g_storage.save(ar.slot, c, next)) res = locker::Result::STORAGE_ERROR;
      } else if (res == locker::Result::OK) {
        if (c.rec.failures || c.rec.blocked ||
            (locker::validTxId(ar.txId) && strcmp(c.rec.txId, ar.txId) != 0)) {
          locker::Record next = c.rec;
          next.failures = 0;
          next.blocked = 0;
          if (locker::validTxId(ar.txId)) {
            snprintf(next.txId, sizeof(next.txId), "%s", ar.txId);
          }
          next.version++;
          if (!g_storage.save(ar.slot, c, next)) res = locker::Result::STORAGE_ERROR;
        }
      }

      if (res == locker::Result::OK) {
        startRelayPulse(ar.slot, true, ar.id, ss, ar.http);
      } else {
        memset(c.authPin, 0, sizeof(c.authPin));
        sendAck(ar.id, ar.slot, res, ar.http);
      }
      memset(ar.pin, 0, sizeof(ar.pin));
    }

    // Proses perintah masuk dari Keypad
    InputCmd in{};
    while (xQueueReceive(inputQueue(), &in, 0) == pdTRUE) {
      ss = readShared();
      now = millis();
      if (in.slot >= 3) continue;
      auto& c = g_ctx[in.slot];

      locker::Result res = anyRelayActive()
          ? locker::Result::BUSY
          : (in.owner ? locker::canOwnerRequest(c, ss.sensor[in.slot], now)
                      : locker::canCourierOpen(c, ss.sensor[in.slot], now));

      if (res == locker::Result::OK && in.owner) {
        if (!locker::validPin(in.pin)) {
          res = locker::Result::INVALID_PIN;
        } else if (locker::validPin(c.rec.activePin)) {
          // Verifikasi tunggal memakai PIN transaksi aktif di NVS (bekerja cepat & tahan offline)
          res = locker::verifyOwnerPin(c, in.pin, c.rec.activePin, c.rec.txId);
          if (res == locker::Result::INVALID_PIN) {
            locker::Record next = c.rec;
            if (++next.failures >= 5) {
              next.failures = 0;
              next.blocked = 1;
              c.blockAt = now;
              res = locker::Result::LOCKOUT;
            }
            next.version++;
            if (!g_storage.save(in.slot, c, next)) res = locker::Result::STORAGE_ERROR;
          } else if (res == locker::Result::OK) {
            if (c.rec.failures || c.rec.blocked) {
              locker::Record next = c.rec;
              next.failures = 0;
              next.blocked = 0;
              next.version++;
              if (!g_storage.save(in.slot, c, next)) res = locker::Result::STORAGE_ERROR;
            }
            if (res == locker::Result::OK) {
              memcpy(c.authPin, in.pin, sizeof(c.authPin));
              startRelayPulse(in.slot, true, in.id, ss);
            }
          }
        } else {
          // Fallback: ambil PIN dari Firebase jika belum ada di NVS
          AuthJob job{in.id, in.slot};
          c.authPending = true;
          c.authAt = now;
          c.requestId = in.id;
          memcpy(c.authPin, in.pin, sizeof(c.authPin));
          if (xQueueSend(authQueue(), &job, 0) != pdTRUE) {
            c.authPending = false;
            memset(c.authPin, 0, sizeof(c.authPin));
            res = locker::Result::BUSY;
          }
        }
      } else if (res == locker::Result::OK) {
        locker::Record next = c.rec;
        next.reserved = 1;
        next.version++;
        if (g_storage.save(in.slot, c, next)) {
          startRelayPulse(in.slot, false, in.id, ss);
        } else {
          res = locker::Result::STORAGE_ERROR;
        }
      }

      if (res != locker::Result::OK) {
        sendAck(in.id, in.slot, res);
      }
      memset(in.pin, 0, sizeof(in.pin));
    }

    publishAll(ss, millis());
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

bool startControlTask() {
  return xTaskCreatePinnedToCore(controlTask, "control", 6144, nullptr, 3, &g_controlHandle, 1) == pdPASS;
}

unsigned controlStackHighWaterMark() {
  return g_controlHandle ? (unsigned)uxTaskGetStackHighWaterMark(g_controlHandle) : 0;
}

} // namespace app
