#include "NetworkService.h"
#include "Config.h"
#include "FirebaseAuth.h"
#include "LockerCore.h"
#include "Secrets.h"
#include "SharedState.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_task_wdt.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

namespace app {

static FirebaseAuth g_auth;
static TaskHandle_t g_networkHandle = nullptr;

static int executeHttps(const char* method, const char* path, const char* idToken,
                        const String& payload, char* respBuf, size_t respCap) {
  if (respBuf && respCap) respBuf[0] = '\0';
  if (WiFi.status() != WL_CONNECTED) return -1000;
  if (!idToken || !idToken[0]) return -1100;
  if (time(nullptr) < 1700000000) return -1103;

  WiFiClientSecure client;
  client.setCACert(ROOT_CA_PEM);
  client.setHandshakeTimeout(3);

  HTTPClient http;
  http.setConnectTimeout(2500);
  http.setTimeout(2500);
  http.useHTTP10(true);
  http.setReuse(false);

  String url;
  url.reserve(strlen(DATABASE_URL) + strlen(path) + strlen(idToken) + 32);
  url = DATABASE_URL;
  url += path;
  url += ".json?auth=";
  url += idToken;
  if (!respBuf) url += "&print=silent";

  if (!http.begin(client, url)) return -1001;
  http.addHeader("Content-Type", "application/json");

  int status = http.sendRequest(method, payload);
  if (status == 200 && respBuf && respCap) {
    int n = http.getSize();
    if (n >= 0 && size_t(n) >= respCap) {
      status = -1101;
    } else {
      BoundedResponse sink(respBuf, respCap);
      int readLen = http.writeToStream(&sink);
      if (sink.overflow() || readLen < 0 || (n >= 0 && readLen != n)) {
        respBuf[0] = '\0';
        status = -1102;
      }
    }
  }
  http.end();
  return status;
}

static int restAuthorized(const char* method, const char* path,
                          const String& payload, char* respBuf, size_t respCap) {
  uint32_t now = millis();
  if (!g_auth.ensureToken(now)) {
    return g_auth.lastHttp() ? g_auth.lastHttp() : -1100;
  }

  int status = executeHttps(method, path, g_auth.idToken(), payload, respBuf, respCap);
  if (status == 401) {
    // Tangani token kedaluwarsa dengan forceRefresh dan tepat 1x retry terbatas
    Serial.println("[NET] HTTP 401 -> refresh token dan coba 1x");
    if (g_auth.forceRefresh(millis())) {
      status = executeHttps(method, path, g_auth.idToken(), payload, respBuf, respCap);
    } else {
      status = g_auth.lastHttp() ? g_auth.lastHttp() : 401;
    }
  }
  return status;
}

static void fetchPinAndTx(const AuthJob& job) {
  AuthReply reply{};
  reply.id = job.id;
  reply.slot = job.slot;

  char path[64], raw[96];
  snprintf(path, sizeof(path), "/%s/keadaan/kode_random", cfg::ACCOUNT[job.slot]);
  reply.http = restAuthorized("GET", path, "", raw, sizeof(raw));

  if (reply.http == 200) {
    JsonDocument doc;
    if (!deserializeJson(doc, raw) && doc.is<const char*>()) {
      const char* p = doc.as<const char*>();
      if (p && strlen(p) == 8) {
        for (uint8_t i = 0; i < 8; ++i) {
          char c = p[i];
          reply.pin[i] = (c >= 'a' && c <= 'd') ? char(c - 32) : c;
        }
        if (!locker::validPin(reply.pin)) {
          memset(reply.pin, 0, sizeof(reply.pin));
        }
      }
    }

    // Baca transaction_id dari backend jika tersedia
    char txPath[64], txRaw[96];
    snprintf(txPath, sizeof(txPath), "/%s/keadaan/transaction_id", cfg::ACCOUNT[job.slot]);
    int txHttp = restAuthorized("GET", txPath, "", txRaw, sizeof(txRaw));
    if (txHttp == 200) {
      JsonDocument txDoc;
      if (!deserializeJson(txDoc, txRaw) && txDoc.is<const char*>()) {
        const char* tx = txDoc.as<const char*>();
        if (locker::validTxId(tx)) {
          snprintf(reply.txId, sizeof(reply.txId), "%s", tx);
        }
      }
    }
    memset(txRaw, 0, sizeof(txRaw));
  }

  memset(raw, 0, sizeof(raw));
  if (xQueueSend(replyQueue(), &reply, pdMS_TO_TICKS(50)) != pdTRUE) {
    Serial.println("[NET] Reply queue penuh");
  }
  memset(reply.pin, 0, sizeof(reply.pin));
}

static bool viewChanged(const View& a, const View& b) {
  return a.state != b.state || a.active != b.active || a.known != b.known ||
         a.doorReady != b.doorReady || (a.doorReady && a.closed != b.closed) ||
         a.version != b.version || a.eventId != b.eventId ||
         a.ackRequestId != b.ackRequestId || a.ackResult != b.ackResult;
}

static bool patchLockerState(uint8_t slot, const View& v, int& outHttp) {
  if (!v.known) return true;
  JsonDocument doc;
  doc["paket"] = v.active ? 1 : 0;
  if (v.doorReady) {
    doc["loker"] = v.closed ? "tertutup" : "terbuka";
  }
  doc["fsm"] = locker::stateName(v.state);
  doc["gangguan"] = (v.state == locker::State::GANGGUAN) ? 1 : 0;
  doc["version"] = v.version;
  doc["event_id"] = v.eventId;
  doc["transaction_id"] = (v.active && v.txId[0]) ? v.txId : "";
  doc["active_tx_id"] = (v.active && v.txId[0]) ? v.txId : "";
  doc["kode_random"] = (v.active && locker::validPin(v.activePin)) ? v.activePin : "";
  if (v.ackRequestId > 0) {
    JsonObject ackObj = doc["ack"].to<JsonObject>();
    ackObj["request_id"] = v.ackRequestId;
    ackObj["result"] = locker::resultName(v.ackResult);
    ackObj["event_id"] = v.eventId;
  }

  String payload;
  payload.reserve(384);
  serializeJson(doc, payload);

  char path[64];
  snprintf(path, sizeof(path), "/%s/keadaan", cfg::ACCOUNT[slot]);
  outHttp = restAuthorized("PATCH", path, payload, nullptr, 0);
  return (outHttp == 200 || outHttp == 204);
}

static void pushHistoryIfNeeded(uint8_t slot, const View& prev, const View& cur, bool hadPrev) {
  if (!hadPrev) return;
  const char* evType = nullptr;
  if (cur.state == locker::State::TERISI_TERKUNCI && !prev.active && cur.active) {
    evType = "TERIMA_PAKET";
  } else if (cur.state == locker::State::KOSONG && prev.active && !cur.active) {
    evType = "AMBIL_PAKET";
  } else if (cur.state == locker::State::GANGGUAN && prev.state != locker::State::GANGGUAN) {
    evType = "GANGGUAN";
  }
  if (!evType) return;

  JsonDocument hist;
  hist["type"] = evType;
  hist["fsm"] = locker::stateName(cur.state);
  hist["transaction_id"] = cur.txId[0] ? cur.txId : prev.txId;
  hist["event_id"] = cur.eventId;
  hist["timestamp"] = uint64_t(time(nullptr)) * 1000ULL;

  String payload;
  payload.reserve(192);
  serializeJson(hist, payload);

  char path[64];
  snprintf(path, sizeof(path), "/riwayat/%s", cfg::ACCOUNT[slot]);
  int rc = restAuthorized("POST", path, payload, nullptr, 0);
  if (rc != 200 && rc != 204) {
    Serial.printf("[NET] POST riwayat L%u HTTP=%d\n", slot + 1, rc);
  }
}

static void networkTask(void*) {
  esp_task_wdt_add(nullptr);
  WiFi.persistent(false); // Hindari penulisan flash Wi-Fi berulang saat colok-cabut daya
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  configTime(0, 0, "time.google.com", "pool.ntp.org", "id.pool.ntp.org");

  uint32_t reconnectAt = millis();
  uint32_t sentAt[3] = {};
  uint32_t backoffAt = 0;
  uint32_t backoffMs = 1000;
  bool everSent[3] = {};
  bool wasConnected = false;
  View lastSent[3]{};

  for (;;) {
    esp_task_wdt_reset();

    AuthJob job{};
    if (xQueueReceive(authQueue(), &job, pdMS_TO_TICKS(30)) == pdTRUE) {
      fetchPinAndTx(job);
      writeNetworkStatus(WiFi.status() == WL_CONNECTED, g_auth.hasValidToken(millis()), g_auth.lastHttp());
      continue;
    }

    uint32_t now = millis();
    if (WiFi.status() != WL_CONNECTED) {
      wasConnected = false;
      writeNetworkStatus(false, false, -1000);
      for (uint8_t i = 0; i < 3; ++i) everSent[i] = false;
      if (locker::elapsed(now, reconnectAt, 30000)) {
        reconnectAt = now;
        WiFi.disconnect(false);
        WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
        Serial.println("[NET] Menghubungkan ulang Wi-Fi...");
      }
      continue;
    }

    if (!wasConnected) {
      wasConnected = true;
      if (time(nullptr) < 1700000000) {
        configTime(0, 0, "time.google.com", "pool.ntp.org", "id.pool.ntp.org");
      }
    }

    bool authOK = g_auth.ensureToken(now);
    writeNetworkStatus(true, authOK, g_auth.lastHttp());
    if (!authOK) continue;

    if (backoffAt != 0 && !locker::elapsed(now, backoffAt, backoffMs)) {
      continue;
    }

    for (uint8_t i = 0; i < 3; ++i) {
      esp_task_wdt_reset();
      SharedSnapshot ss = readShared();
      now = millis();
      const auto& v = ss.view[i];
      if (!v.known) continue;

      bool dirty = !everSent[i] || viewChanged(lastSent[i], v) ||
                   locker::elapsed(now, sentAt[i], cfg::HEARTBEAT_MS);
      if (!dirty) continue;

      int rc = 0;
      if (patchLockerState(i, v, rc)) {
        pushHistoryIfNeeded(i, lastSent[i], v, everSent[i]);
        lastSent[i] = v;
        everSent[i] = true;
        sentAt[i] = millis();
        backoffMs = 1000;
        backoffAt = 0;
        writeNetworkStatus(true, g_auth.hasValidToken(millis()), rc);
      } else {
        Serial.printf("[NET] PATCH L%u gagal HTTP=%d\n", i + 1, rc);
        backoffAt = millis();
        backoffMs = (backoffMs < 16000) ? (backoffMs * 2) : 30000;
        writeNetworkStatus(true, g_auth.hasValidToken(millis()), rc);
        break;
      }
    }
  }
}

bool startNetworkTask() {
  return xTaskCreatePinnedToCore(networkTask, "firebase", 12288, nullptr, 1, &g_networkHandle, 0) == pdPASS;
}

unsigned networkStackHighWaterMark() {
  return g_networkHandle ? (unsigned)uxTaskGetStackHighWaterMark(g_networkHandle) : 0;
}

} // namespace app
