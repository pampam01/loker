#include "AppMain.h"
#include "Config.h"
#include "ControlService.h"
#include "Diagnostics.h"
#include "KeypadUiService.h"
#include "LockerCore.h"
#include "NetworkService.h"
#include "SensorService.h"
#include "SharedState.h"
#include <Arduino.h>
#include <esp_arduino_version.h>
#include <esp_task_wdt.h>

namespace {

app::SensorService   g_sensors;
app::KeypadUiService g_ui;
app::Diagnostics     g_diag;

void initWatchdog() {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  esp_task_wdt_config_t wdtCfg{};
  wdtCfg.timeout_ms = cfg::WDT_TIMEOUT_SEC * 1000U;
  wdtCfg.idle_core_mask = 0;
  wdtCfg.trigger_panic = true;
  esp_task_wdt_reconfigure(&wdtCfg);
#else
  esp_task_wdt_init(cfg::WDT_TIMEOUT_SEC, true);
#endif
  esp_task_wdt_add(nullptr);
}

} // namespace

void appSetup() {
  Serial.begin(115200);
  g_sensors.init();
  g_ui.init();

  if (!app::initQueues()) {
    Serial.println("[BOOT] Gagal membuat static queue. Relay OFF.");
    g_ui.showFatal("ERR: QUEUE FAIL", "Restart ESP32");
    while (true) delay(1000);
  }

  initWatchdog();

  if (!app::startControlTask()) {
    Serial.println("[BOOT] Gagal memulai ControlTask. Relay OFF.");
    g_ui.showFatal("ERR: CONTROL", "Restart ESP32");
    while (true) delay(1000);
  }

  app::setSystemOK(true);

  if (!app::startNetworkTask()) {
    Serial.println("[BOOT] NetworkTask gagal; akses kurir lokal tetap aktif.");
  }

  Serial.println("[BOOT] SmartLocker V3 aktif. Tekan 'S' untuk cetak status.");
}

void appLoop() {
  esp_task_wdt_reset();
  if (!app::isSystemOK()) {
    delay(100);
    return;
  }

  g_sensors.poll();
  g_ui.poll();

  if (Serial.available()) {
    char c = Serial.read();
    if (c == 's' || c == 'S') {
      g_diag.printStatus();
    }
  }

  static uint32_t diagAt = 0;
  if (locker::elapsed(millis(), diagAt, cfg::DIAG_INTERVAL_MS)) {
    diagAt = millis();
    g_diag.printStatus();
  }

  delay(1);
}
