#pragma once
#include "TrustRoots.h"

// Isi kredensial lokal Anda sebelum upload ke ESP32. Jangan dipublikasikan ke Git.
constexpr const char* WIFI_SSID          = "wifi-iott";
constexpr const char* WIFI_PASSWORD      = "password-iot";

constexpr const char* DATABASE_URL       = "https://azkafirebase-edi3-default-rtdb.asia-southeast1.firebasedatabase.app";
constexpr const char* FIREBASE_API_KEY   = "AIzaSyDERc1eJzIDyB3pQ5SCrjShsp-ZcK6voxc";
constexpr const char* ESP32_AUTH_EMAIL   = "esp32@gmail.com";
constexpr const char* ESP32_AUTH_PASS    = "esp32123";

constexpr const char* ROOT_CA_PEM        = GOOGLE_TRUST_ROOTS;
