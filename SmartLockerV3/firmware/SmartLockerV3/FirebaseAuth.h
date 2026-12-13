#pragma once
#include <Arduino.h>
#include <stdint.h>

namespace app {

// Stream berbatas ukuran untuk mencegah heap exhaustion dari respons HTTP besar.
class BoundedResponse : public Stream {
public:
  BoundedResponse(char* buf, size_t cap) : buf_(buf), cap_(cap) {
    if (buf_ && cap_) buf_[0] = '\0';
  }
  size_t write(uint8_t b) override { return write(&b, 1); }
  size_t write(const uint8_t* src, size_t n) override;
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
  bool overflow() const { return overflow_; }
  size_t length() const { return used_; }

private:
  char*  buf_;
  size_t cap_;
  size_t used_ = 0;
  bool   overflow_ = false;
};

// Mengelola Firebase Authentication REST API:
// 1. signInWithPassword (identitytoolkit.googleapis.com)
// 2. Auto refresh token sebelum expires_in (securetoken.googleapis.com/v1/token)
// 3. Penanganan HTTP 401 via forceRefresh + exponential backoff terbatas.
class FirebaseAuth {
public:
  bool configured() const;
  bool ensureToken(uint32_t now);
  bool forceRefresh(uint32_t now);
  void invalidate();
  const char* idToken() const { return idToken_; }
  bool hasValidToken(uint32_t now) const;
  int lastHttp() const { return lastHttp_; }

private:
  bool signInWithPassword(uint32_t now);
  bool refreshWithSecureToken(uint32_t now);
  void recordFailure(uint32_t now);
  void recordSuccess(uint32_t now, uint32_t expiresSec);

  char     idToken_[2048]     = {};
  char     refreshToken_[512] = {};
  uint32_t obtainedAt_        = 0;
  uint32_t refreshAfterMs_    = 0;
  uint32_t lastFailedAt_      = 0;
  uint32_t backoffMs_         = 1000;
  bool     backoffActive_     = false;
  bool     hasToken_          = false;
  int      lastHttp_          = 0;
};

} // namespace app
