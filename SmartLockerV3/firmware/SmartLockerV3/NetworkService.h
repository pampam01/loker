#pragma once

namespace app {

// Memulai task jaringan (Wi-Fi, SNTP, Firebase Auth & RTDB sync) pada Core 0.
bool startNetworkTask();
unsigned networkStackHighWaterMark();

} // namespace app
