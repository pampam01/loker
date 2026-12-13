#include "SharedState.h"
#include <Arduino.h>
#include <string.h>

namespace app {

static SharedSnapshot g_shared;
static portMUX_TYPE   g_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool  g_systemOK = false;

static QueueHandle_t g_inputQ = nullptr, g_authQ = nullptr, g_replyQ = nullptr, g_ackQ = nullptr;
static StaticQueue_t g_inputMem, g_authMem, g_replyMem, g_ackMem;
static uint8_t g_inputBuf[4 * sizeof(InputCmd)];
static uint8_t g_authBuf[4 * sizeof(AuthJob)];
static uint8_t g_replyBuf[4 * sizeof(AuthReply)];
static uint8_t g_ackBuf[6 * sizeof(AckMsg)];

bool initQueues() {
  g_inputQ = xQueueCreateStatic(4, sizeof(InputCmd), g_inputBuf, &g_inputMem);
  g_authQ  = xQueueCreateStatic(4, sizeof(AuthJob), g_authBuf, &g_authMem);
  g_replyQ = xQueueCreateStatic(4, sizeof(AuthReply), g_replyBuf, &g_replyMem);
  g_ackQ   = xQueueCreateStatic(6, sizeof(AckMsg), g_ackBuf, &g_ackMem);
  return g_inputQ && g_authQ && g_replyQ && g_ackQ;
}

QueueHandle_t inputQueue() { return g_inputQ; }
QueueHandle_t authQueue()  { return g_authQ; }
QueueHandle_t replyQueue() { return g_replyQ; }
QueueHandle_t ackQueue()   { return g_ackQ; }

SharedSnapshot readShared() {
  portENTER_CRITICAL(&g_mux);
  SharedSnapshot copy = g_shared;
  portEXIT_CRITICAL(&g_mux);
  return copy;
}

void writeDoorSensor(uint8_t slot, bool valid, bool closed, uint32_t at) {
  if (slot >= 3) return;
  portENTER_CRITICAL(&g_mux);
  g_shared.sensor[slot].doorValid = valid;
  if (valid) {
    g_shared.sensor[slot].closed = closed;
    g_shared.sensor[slot].doorAt = at;
  }
  portEXIT_CRITICAL(&g_mux);
}

void writeDistanceSensor(uint8_t slot, float cm, int8_t pkgValue, uint32_t at) {
  if (slot >= 3) return;
  portENTER_CRITICAL(&g_mux);
  g_shared.sensor[slot].distanceCm = cm;
  g_shared.sensor[slot].package = pkgValue;
  g_shared.sensor[slot].sampleAt = at;
  portEXIT_CRITICAL(&g_mux);
}

void writeMpuStatus(const MpuStatus& mpu) {
  portENTER_CRITICAL(&g_mux);
  g_shared.mpu = mpu;
  portEXIT_CRITICAL(&g_mux);
}

void writeViews(const View views[3]) {
  portENTER_CRITICAL(&g_mux);
  for (uint8_t i = 0; i < 3; ++i) {
    g_shared.view[i] = views[i];
  }
  portEXIT_CRITICAL(&g_mux);
}

void writeNetworkStatus(bool online, bool authReady, int lastHttp) {
  portENTER_CRITICAL(&g_mux);
  g_shared.netOnline = online;
  g_shared.authReady = authReady;
  g_shared.lastHttp = lastHttp;
  portEXIT_CRITICAL(&g_mux);
}

void setSystemOK(bool ok) { g_systemOK = ok; }
bool isSystemOK()         { return g_systemOK; }

} // namespace app
