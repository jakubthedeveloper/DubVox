#include "device/block_cycles.h"

#include <algorithm>

#include "device_config.h"

namespace fx::device {
namespace {
constexpr size_t FIRST_TIMED_BLOCK = 0;
}

uint32_t cyclesBetween(uint32_t start, uint32_t end) { return end - start; }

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
    if (cycles > bench::TARGET_CYCLES) ++overTarget_;
    if (cycles > bench::DEADLINE_CYCLES) ++overDeadline_;
}
}  // namespace fx::device
