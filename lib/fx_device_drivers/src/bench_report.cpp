#include "bench_report.h"

#include <Arduino.h>

#include "device_config.h"
#include "fx_config.h"

namespace fx::device {
namespace {
constexpr uint32_t TENTHS_PER_PERCENT = 10;
}  // namespace

void printBenchHeader(const char* buildName, uint32_t cpuMhz, uint32_t stackFreeBytes) {
    Serial.printf("bench build=%s cpu_mhz=%u block_frames=%u deadline_cycles=%u target_cycles=%u runs=%u stack_free_bytes=%u\n", buildName,
                  static_cast<unsigned>(cpuMhz), static_cast<unsigned>(fx::audio::BLOCK_FRAMES),
                  static_cast<unsigned>(audio_budget::DEADLINE_CYCLES), static_cast<unsigned>(audio_budget::TARGET_CYCLES),
                  static_cast<unsigned>(bench::RUNS), static_cast<unsigned>(stackFreeBytes));
}

void printBenchCase(const char* name, const BlockCycles& cycles) {
    const uint32_t tenths = tenthsOfPercentOfDeadline(cycles.slowestCycles());
    Serial.printf("case name=%s blocks=%u average_cycles=%u first_block_cycles=%u slowest_cycles=%u "
                  "slowest_at_s=%.2f slowest_percent=%u.%u over_target=%u over_deadline=%u\n",
                  name, static_cast<unsigned>(cycles.blocks()), static_cast<unsigned>(cycles.averageCycles()),
                  static_cast<unsigned>(cycles.firstBlockCycles()), static_cast<unsigned>(cycles.slowestCycles()),
                  secondsOfBlock(cycles.slowestBlock()), static_cast<unsigned>(tenths / TENTHS_PER_PERCENT),
                  static_cast<unsigned>(tenths % TENTHS_PER_PERCENT), static_cast<unsigned>(cycles.overTarget()),
                  static_cast<unsigned>(cycles.overDeadline()));
}

void printBenchDone() { Serial.println("done"); }
}  // namespace fx::device
