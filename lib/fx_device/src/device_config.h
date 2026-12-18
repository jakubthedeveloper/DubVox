#pragma once
#include <cstddef>
#include <cstdint>

// Constants of the device build. The tuning of the sound is in fx_config.h; this file holds the platform and the
// diagnostics only.
namespace fx::device {
// Data bus address ranges of the ESP32; each END is exclusive.
// External RAM (PSRAM): esp32-datasheet p28 (memory map table), esp32-technical-reference-manual p71 (Table 3.3-4).
inline constexpr uintptr_t EXTERNAL_RAM_START = 0x3F800000;
inline constexpr uintptr_t EXTERNAL_RAM_END = 0x3FC00000;
// Internal data RAM: esp32-technical-reference-manual p68-69.
inline constexpr uintptr_t INTERNAL_RAM_START = 0x3FFAE000;
inline constexpr uintptr_t INTERNAL_RAM_END = 0x40000000;
static_assert(EXTERNAL_RAM_START < EXTERNAL_RAM_END, "the external RAM window must not be empty");
static_assert(INTERNAL_RAM_START < INTERNAL_RAM_END, "the internal RAM window must not be empty");
static_assert(EXTERNAL_RAM_END <= INTERNAL_RAM_START, "the external and internal windows must not overlap");

// The byte the self check fills the core memory with before building the box: 0xFF bytes read as NaN floats and as
// 0xFFFFFFFF tape positions.
inline constexpr unsigned char GARBAGE_BYTE = 0xFF;
// How long a halted or idle firmware sleeps between wake-ups.
inline constexpr uint32_t IDLE_PERIOD_MS = 1000;

// Serial diagnostics are off unless a category is switched on here.
namespace diagnostics {
// The report of the memory at boot and the self check that goes with it.
inline constexpr bool BOOT_REPORT = true;
inline constexpr uint32_t SERIAL_BAUD = 115200;
// How much silence the boot self check feeds the box.
inline constexpr uint32_t SELF_CHECK_SILENCE_MS = 2000;
static_assert(SELF_CHECK_SILENCE_MS >= 100 && SELF_CHECK_SILENCE_MS <= 10000,
              "the self check needs 100 to 10000 ms of silence");
}  // namespace diagnostics
}  // namespace fx::device
