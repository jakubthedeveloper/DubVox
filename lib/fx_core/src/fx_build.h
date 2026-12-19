#pragma once

namespace fx {

// How this library was compiled, from the compiler's predefined macros and FX_HOT_IN_IRAM: "O2-iram" on the ESP32,
// "O0" on the host's native tests. The device bench prints it, so a build flag that did not reach the core shows.
const char* buildName();

}  // namespace fx
