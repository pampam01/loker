#pragma once

namespace app {

// Memulai task single-writer FSM & pengendali relay pada Core 1.
bool startControlTask();
unsigned controlStackHighWaterMark();

} // namespace app
