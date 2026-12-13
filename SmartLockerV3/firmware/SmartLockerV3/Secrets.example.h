#pragma once
#include "TrustRoots.h"

// Salin file ini menjadi Secrets.h dan isi kredensial lokal Anda.
// JANGAN pernah mempublikasikan Secrets.h atau menaruh Service Account Private Key di sini.

constexpr const char* WIFI_SSID          = "ISI_WIFI_SSID";
constexpr const char* WIFI_PASSWORD      = "ISI_WIFI_PASSWORD";

constexpr const char* DATABASE_URL       = "https://azkafirebase-edi3-default-rtdb.asia-southeast1.firebasedatabase.app";
constexpr const char* FIREBASE_API_KEY   = "ISI_FIREBASE_WEB_API_KEY";
constexpr const char* ESP32_AUTH_EMAIL   = "esp32@gmail.com";
constexpr const char* ESP32_AUTH_PASS    = "ISI_PASSWORD_AKUN_ESP32";

// Wajib berisi trust anchor PEM untuk verifikasi TLS produksi.
constexpr const char* ROOT_CA_PEM        = GOOGLE_TRUST_ROOTS;
