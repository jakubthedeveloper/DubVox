#pragma once
#include <cstddef>
#include <cstdint>

#include "fx_config.h"

// Constants of the device build. The tuning of the sound is in fx_config.h; this file holds the platform, the audio
// core's block budget, the diagnostics and the bench settings.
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
// What the audio core has to finish in one block; the bench measures against it, the I2S task will too.
namespace audio_budget {
inline constexpr uint32_t CPU_MHZ = 240;
// One block of BLOCK_FRAMES at SAMPLE_RATE_HZ, in CPU cycles, rounded down. 64-bit: the product does not fit in 32.
inline constexpr uint32_t DEADLINE_CYCLES = static_cast<uint32_t>(
    static_cast<uint64_t>(fx::audio::BLOCK_FRAMES) * CPU_MHZ * 1000000ULL / fx::audio::SAMPLE_RATE_HZ);
static_assert(DEADLINE_CYCLES == 348299, "one block at 240 MHz is 348,299 cycles");
// The slowest block should stay under 70 % of the deadline, rounded down to the hundred.
inline constexpr uint32_t TARGET_PERCENT_OF_DEADLINE = 70;
inline constexpr uint32_t PERCENT_DIVISOR = 100;
inline constexpr uint32_t TARGET_ROUNDING_CYCLES = 100;
inline constexpr uint32_t TARGET_CYCLES =
    DEADLINE_CYCLES * TARGET_PERCENT_OF_DEADLINE / PERCENT_DIVISOR / TARGET_ROUNDING_CYCLES * TARGET_ROUNDING_CYCLES;
static_assert(TARGET_CYCLES == 243800, "70 % of the deadline, rounded down to the hundred, is 243,800 cycles");
}  // namespace audio_budget

// The on-device CPU bench (tools/device_bench).
namespace bench {
// Each case runs this many times, each time on a fresh box.
inline constexpr uint32_t RUNS = 3;
static_assert(RUNS >= 1 && RUNS <= 10, "the bench runs each case 1 to 10 times");
inline constexpr int TASK_CORE = 1;
// Below the 24 of the ESP-IDF timer and system tasks.
inline constexpr unsigned TASK_PRIORITY = 20;
static_assert(TASK_PRIORITY < 24, "the bench task stays below the system tasks");
inline constexpr uint32_t TASK_STACK_BYTES = 8192;
}  // namespace bench
}  // namespace fx::device
