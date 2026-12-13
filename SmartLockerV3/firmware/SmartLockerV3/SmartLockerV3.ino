// SmartLocker V3 — Entry point tipis untuk Arduino IDE / arduino-cli.
// Include library eksternal dicantumkan di .ino agar dependency resolver Arduino menemukannya.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <LiquidCrystal_I2C.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <Wire.h>

#include "AppMain.h"

void setup() {
  appSetup();
}

void loop() {
  appLoop();
}
