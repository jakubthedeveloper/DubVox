#include "device/block_cycles.h"

#include <algorithm>

#include "device_config.h"
#include "fx_config.h"

namespace fx::device {
namespace {
constexpr size_t FIRST_TIMED_BLOCK = 0;
constexpr uint64_t TENTHS_OF_PERCENT_IN_WHOLE = 1000;
}

uint32_t cyclesBetween(uint32_t start, uint32_t end) { return end - start; }

uint32_t tenthsOfPercentOfDeadline(uint32_t cycles) {
    constexpr uint64_t DEADLINE = audio_budget::DEADLINE_CYCLES;
    return static_cast<uint32_t>((cycles * TENTHS_OF_PERCENT_IN_WHOLE + DEADLINE / 2) / DEADLINE);
}

double secondsOfBlock(size_t block) {
    return static_cast<double>(block) * fx::audio::BLOCK_FRAMES / fx::audio::SAMPLE_RATE_HZ;
}

uint32_t BlockCycles::averageCycles() const {
    return blocks_ == 0 ? 0 : static_cast<uint32_t>(totalCycles_ / blocks_);
}

void BlockCycles::add(uint32_t cycles, size_t timedBlockIndex) {
    ++blocks_;
    totalCycles_ += cycles;
    if (timedBlockIndex == FIRST_TIMED_BLOCK) {
        firstBlockCycles_ = std::max(firstBlockCycles_, cycles);
        return;
    }
    if (cycles > slowestCycles_) {
        slowestCycles_ = cycles;
        slowestBlock_ = timedBlockIndex;
    }
    if (cycles > audio_budget::TARGET_CYCLES) ++overTarget_;
    if (cycles > audio_budget::DEADLINE_CYCLES) ++overDeadline_;
}
}  // namespace fx::device
