#pragma once
#include "LockerCore.h"
#include <stdint.h>

namespace app {

// Mengelola NVS persisten untuk transaksi aktif dan lockout (fail-closed).
class StorageService {
public:
  void initAll(locker::Context ctx[3]);
  bool save(uint8_t slot, locker::Context& c, const locker::Record& next);
};

} // namespace app
