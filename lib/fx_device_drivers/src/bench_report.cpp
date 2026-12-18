#include "bench_report.h"

#include <Arduino.h>

#include "device_config.h"
#include "fx_config.h"

namespace fx::device {
namespace {
constexpr uint32_t PERCENT_TENTHS = 1000;
constexpr uint32_t TENTHS_PER_PERCENT = 10;

// The slowest block's start, in seconds from the start of the timed part. The report may use double.
double secondsAtBlock(size_t block) {
    return static_cast<double>(block) * fx::audio::BLOCK_FRAMES / fx::audio::SAMPLE_RATE_HZ;
}

uint32_t slowestTenthsOfPercent(const BlockCycles& cycles) {
    return static_cast<uint32_t>(static_cast<uint64_t>(cycles.slowestCycles()) * PERCENT_TENTHS /
                                 bench::DEADLINE_CYCLES);
}
}  // namespace

void printBenchHeader(const char* buildName, uint32_t cpuMhz) {
    Serial.printf("bench build=%s cpu_mhz=%u block_frames=%u deadline_cycles=%u target_cycles=%u runs=%u\n", buildName,
                  static_cast<unsigned>(cpuMhz), static_cast<unsigned>(fx::audio::BLOCK_FRAMES),
                  static_cast<unsigned>(bench::DEADLINE_CYCLES), static_cast<unsigned>(bench::TARGET_CYCLES),
                  static_cast<unsigned>(bench::RUNS));
}

void printBenchCase(const char* name, const BlockCycles& cycles) {
    const uint32_t tenths = slowestTenthsOfPercent(cycles);
    Serial.printf("case name=%s blocks=%u average_cycles=%u first_block_cycles=%u slowest_cycles=%u "
                  "slowest_at_s=%.2f slowest_percent=%u.%u over_target=%u over_deadline=%u\n",
                  name, static_cast<unsigned>(cycles.blocks()), static_cast<unsigned>(cycles.averageCycles()),
                  static_cast<unsigned>(cycles.firstBlockCycles()), static_cast<unsigned>(cycles.slowestCycles()),
                  secondsAtBlock(cycles.slowestBlock()), static_cast<unsigned>(tenths / TENTHS_PER_PERCENT),
                  static_cast<unsigned>(tenths % TENTHS_PER_PERCENT), static_cast<unsigned>(cycles.overTarget()),
                  static_cast<unsigned>(cycles.overDeadline()));
}

void printBenchDone() { Serial.println("done"); }
}  // namespace fx::device
