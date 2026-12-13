#pragma once
#include "LockerCore.h"
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <stdint.h>

namespace app {

struct InputCmd {
  uint32_t id = 0;
  uint8_t  slot = 0;
  bool     owner = false;
  char     pin[9] = {};
};

struct AuthJob {
  uint32_t id = 0;
  uint8_t  slot = 0;
};

struct AuthReply {
  uint32_t id = 0;
  uint8_t  slot = 0;
  int      http = 0;
  char     pin[9] = {};
  char     txId[32] = {};
};

struct AckMsg {
  uint32_t       id = 0;
  uint8_t        slot = 0;
  locker::Result result = locker::Result::OK;
  int            http = 0;
  uint32_t       eventId = 0;
};

struct View {
  locker::State  state = locker::State::RECOVERY;
  bool           active = false;
  bool           relay = false;
  bool           known = false;
  bool           doorReady = false;
  bool           closed = false;
  int8_t         packageRaw = -1;
  float          distanceCm = -1.0f;
  uint8_t        failures = 0;
  uint32_t       version = 0;
  uint32_t       eventId = 0;
  uint32_t       ackRequestId = 0;
  locker::Result ackResult = locker::Result::OK;
  char           txId[32] = {};
  char           activePin[9] = {};
};

struct MpuStatus {
  bool     ready = false;
  float    deltaG = 0.0f;
  float    peakDeltaG = 0.0f;
  uint32_t sampledAt = 0;
  uint32_t shockAt = 0;
  bool     shockValid = false;
};

struct SharedSnapshot {
  locker::Sensor sensor[3];
  View           view[3];
  MpuStatus      mpu;
  bool           authReady = false;
  bool           netOnline = false;
  int            lastHttp = 0;
};

bool initQueues();
QueueHandle_t inputQueue();
QueueHandle_t authQueue();
QueueHandle_t replyQueue();
QueueHandle_t ackQueue();

SharedSnapshot readShared();
void writeDoorSensor(uint8_t slot, bool valid, bool closed, uint32_t at);
void writeDistanceSensor(uint8_t slot, float cm, int8_t pkgValue, uint32_t at);
void writeMpuStatus(const MpuStatus& mpu);
void writeViews(const View views[3]);
void writeNetworkStatus(bool online, bool authReady, int lastHttp);

void setSystemOK(bool ok);
bool isSystemOK();

} // namespace app
