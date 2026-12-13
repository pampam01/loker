#include "FirebaseAuth.h"
#include "LockerCore.h"
#include "Secrets.h"
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <string.h>
#include <time.h>

namespace app {

size_t BoundedResponse::write(const uint8_t* src, size_t n) {
  if (!buf_ || cap_ == 0) return 0;
  if (n > cap_ - 1 - used_) {
    overflow_ = true;
    return 0;
  }
  memcpy(buf_ + used_, src, n);
  used_ += n;
  buf_[used_] = '\0';
  return n;
}

bool FirebaseAuth::configured() const {
  return WIFI_SSID[0] && DATABASE_URL[0] && ROOT_CA_PEM[0] &&
         FIREBASE_API_KEY[0] && ESP32_AUTH_EMAIL[0] && ESP32_AUTH_PASS[0] &&
         strcmp(FIREBASE_API_KEY, "ISI_FIREBASE_WEB_API_KEY") != 0 &&
         strcmp(ESP32_AUTH_PASS, "ISI_PASSWORD_AKUN_ESP32") != 0;
}

bool FirebaseAuth::hasValidToken(uint32_t now) const {
  if (!hasToken_ || idToken_[0] == '\0') return false;
  return !locker::elapsed(now, obtainedAt_, refreshAfterMs_);
}

void FirebaseAuth::invalidate() {
  hasToken_ = false;
  idToken_[0] = '\0';
}

void FirebaseAuth::recordFailure(uint32_t now) {
  lastFailedAt_ = now;
  backoffActive_ = true;
  backoffMs_ = (backoffMs_ < 16000) ? (backoffMs_ * 2) : 30000;
}

void FirebaseAuth::recordSuccess(uint32_t now, uint32_t expiresSec) {
  obtainedAt_ = now;
  // Refresh 120 detik sebelum expires_in berakhir (default Firebase = 3600 detik -> 3480 detik).
  refreshAfterMs_ = (expiresSec > 180) ? ((expiresSec - 120) * 1000UL)
                                       : ((expiresSec > 10 ? expiresSec / 2 : 5) * 1000UL);
  hasToken_ = true;
  backoffActive_ = false;
  backoffMs_ = 1000;
}

bool FirebaseAuth::ensureToken(uint32_t now) {
  if (!configured()) {
    lastHttp_ = -1100;
    return false;
  }
  if (WiFi.status() != WL_CONNECTED) {
    lastHttp_ = -1000;
    return false;
  }
  if (time(nullptr) < 1700000000) {
    lastHttp_ = -1103; // Waktu NTP belum sinkron untuk verifikasi sertifikat TLS
    return false;
  }
  if (hasValidToken(now)) return true;
  if (backoffActive_ && !locker::elapsed(now, lastFailedAt_, backoffMs_)) {
    return false;
  }
  if (refreshToken_[0] != '\0') {
    if (refreshWithSecureToken(now)) return true;
    // Jika refresh token ditolak permanen (400/401/403), coba login ulang dengan password
    if (lastHttp_ == 400 || lastHttp_ == 401 || lastHttp_ == 403) {
      refreshToken_[0] = '\0';
      return signInWithPassword(now);
    }
    return false;
  }
  return signInWithPassword(now);
}

bool FirebaseAuth::forceRefresh(uint32_t now) {
  invalidate();
  backoffActive_ = false; // Abaikan backoff sesaat untuk pemulihan 401
  if (refreshToken_[0] != '\0' && refreshWithSecureToken(now)) {
    return true;
  }
  refreshToken_[0] = '\0';
  return signInWithPassword(now);
}

bool FirebaseAuth::signInWithPassword(uint32_t now) {
  WiFiClientSecure client;
  client.setCACert(ROOT_CA_PEM);
  client.setHandshakeTimeout(3);

  HTTPClient http;
  http.setConnectTimeout(2500);
  http.setTimeout(3000);
  http.useHTTP10(true);
  http.setReuse(false);

  char url[192];
  snprintf(url, sizeof(url),
           "https://identitytoolkit.googleapis.com/v1/accounts:signInWithPassword?key=%s",
           FIREBASE_API_KEY);

  if (!http.begin(client, url)) {
    lastHttp_ = -1001;
    recordFailure(now);
    return false;
  }
  http.addHeader("Content-Type", "application/json");

  JsonDocument req;
  req["email"] = ESP32_AUTH_EMAIL;
  req["password"] = ESP32_AUTH_PASS;
  req["returnSecureToken"] = true;
  String body;
  serializeJson(req, body);

  int status = http.POST(body);
  lastHttp_ = status;

  static char rawResp[3584];
  bool ok = false;
  if (status == 200) {
    BoundedResponse sink(rawResp, sizeof(rawResp));
    int readLen = http.writeToStream(&sink);
    if (!sink.overflow() && readLen > 0) {
      JsonDocument resp;
      if (!deserializeJson(resp, rawResp)) {
        const char* tok = resp["idToken"] | "";
        const char* ref = resp["refreshToken"] | "";
        const char* expStr = resp["expiresIn"] | "3600";
        uint32_t expSec = strtoul(expStr, nullptr, 10);
        if (tok[0] && strlen(tok) < sizeof(idToken_) && strlen(ref) < sizeof(refreshToken_)) {
          snprintf(idToken_, sizeof(idToken_), "%s", tok);
          snprintf(refreshToken_, sizeof(refreshToken_), "%s", ref);
          recordSuccess(now, expSec ? expSec : 3600);
          ok = true;
        }
      }
    }
  }
  memset(rawResp, 0, sizeof(rawResp));
  http.end();

  if (!ok) {
    Serial.printf("[AUTH] signInWithPassword gagal HTTP=%d\n", status);
    recordFailure(now);
  } else {
    Serial.println("[AUTH] signInWithPassword sukses");
  }
  return ok;
}

bool FirebaseAuth::refreshWithSecureToken(uint32_t now) {
  WiFiClientSecure client;
  client.setCACert(ROOT_CA_PEM);
  client.setHandshakeTimeout(3);

  HTTPClient http;
  http.setConnectTimeout(2500);
  http.setTimeout(3000);
  http.useHTTP10(true);
  http.setReuse(false);

  char url[192];
  snprintf(url, sizeof(url), "https://securetoken.googleapis.com/v1/token?key=%s", FIREBASE_API_KEY);

  if (!http.begin(client, url)) {
    lastHttp_ = -1001;
    recordFailure(now);
    return false;
  }
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");

  String form;
  form.reserve(600);
  form = "grant_type=refresh_token&refresh_token=";
  form += refreshToken_;

  int status = http.POST(form);
  lastHttp_ = status;

  static char rawResp[3584];
  bool ok = false;
  if (status == 200) {
    BoundedResponse sink(rawResp, sizeof(rawResp));
    int readLen = http.writeToStream(&sink);
    if (!sink.overflow() && readLen > 0) {
      JsonDocument resp;
      if (!deserializeJson(resp, rawResp)) {
        const char* tok = resp["id_token"] | "";
        const char* ref = resp["refresh_token"] | "";
        const char* expStr = resp["expires_in"] | "3600";
        uint32_t expSec = strtoul(expStr, nullptr, 10);
        if (tok[0] && strlen(tok) < sizeof(idToken_) && strlen(ref) < sizeof(refreshToken_)) {
          snprintf(idToken_, sizeof(idToken_), "%s", tok);
          snprintf(refreshToken_, sizeof(refreshToken_), "%s", ref);
          recordSuccess(now, expSec ? expSec : 3600);
          ok = true;
        }
      }
    }
  }
  memset(rawResp, 0, sizeof(rawResp));
  http.end();

  if (!ok) {
    Serial.printf("[AUTH] Refresh token gagal HTTP=%d\n", status);
    recordFailure(now);
  } else {
    Serial.println("[AUTH] Refresh token sukses");
  }
  return ok;
}

} // namespace app
