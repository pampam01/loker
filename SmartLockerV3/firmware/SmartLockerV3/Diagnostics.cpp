#include "Diagnostics.h"
#include "Config.h"
#include "ControlService.h"
#include "LockerCore.h"
#include "NetworkService.h"
#include "SharedState.h"
#include <Arduino.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace app {

void Diagnostics::printStatus() {
  SharedSnapshot ss = readShared();
  Serial.println("--- STATUS SMARTLOCKER V3 ---");
  Serial.printf("[NET] wifi=%s auth=%s lastHTTP=%d\n",
                WiFi.status() == WL_CONNECTED ? "OK" : "OFF",
                ss.authReady ? "READY" : "NO_TOKEN",
                ss.lastHttp);

  for (uint8_t i = 0; i < 3; ++i) {
    const auto& v = ss.view[i];
    const auto& s = ss.sensor[i];
    Serial.printf("L%u (%s/%s) | fsm=%s | active=%d | relay=%d | door=%s | cm=%.1f (raw=%d) | fail=%u | ver=%lu | ev=%lu | tx=%s\n",
                  i + 1, cfg::POS[i], cfg::OWNER[i], locker::stateName(v.state),
                  v.active ? 1 : 0, v.relay ? 1 : 0,
                  v.doorReady ? (v.closed ? "closed" : "open") : "unknown",
                  s.distanceCm, v.packageRaw, v.failures,
                  (unsigned long)v.version, (unsigned long)v.eventId,
                  v.txId[0] ? v.txId : "-");
  }

  Serial.printf("[MPU6050] ready=%d deltaG=%.2fg peak=%.2fg (batas=%.2fg)\n",
                ss.mpu.ready ? 1 : 0, ss.mpu.deltaG, ss.mpu.peakDeltaG, cfg::SHOCK_G);
  Serial.printf("[MEM] free=%u min=%u largest=%u stack(loop=%u ctrl=%u net=%u)\n",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                (unsigned)uxTaskGetStackHighWaterMark(nullptr),
                controlStackHighWaterMark(),
                networkStackHighWaterMark());
}

} // namespace app
