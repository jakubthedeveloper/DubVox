#pragma once
#include <cstddef>
#include <cstdint>

namespace fx::device {
// Cycles from `start` to `end` of a 32-bit counter; right across one wrap.
uint32_t cyclesBetween(uint32_t start, uint32_t end);

// `cycles` as tenths of a percent of the audio deadline, rounded to the nearest tenth.
uint32_t tenthsOfPercentOfDeadline(uint32_t cycles);

// Where block `block` starts, in seconds from the first block. A double: for the report only.
double secondsOfBlock(size_t block);

// The statistics of the blocks of one case, over all its runs.
class BlockCycles {
 public:
    // `timedBlockIndex` 0 is the first timed block of a run: it is counted and averaged but reported on its own, as a
    // cold cache makes it unrepresentative.
    void add(uint32_t cycles, size_t timedBlockIndex);

    size_t blocks() const { return blocks_; }
    uint32_t averageCycles() const;
    uint32_t firstBlockCycles() const { return firstBlockCycles_; }
    uint32_t slowestCycles() const { return slowestCycles_; }
    size_t slowestBlock() const { return slowestBlock_; }
    size_t overTarget() const { return overTarget_; }
    size_t overDeadline() const { return overDeadline_; }

 private:
    size_t blocks_ = 0;
    uint64_t totalCycles_ = 0;
    uint32_t firstBlockCycles_ = 0;
    uint32_t slowestCycles_ = 0;
    size_t slowestBlock_ = 0;
    size_t overTarget_ = 0;
    size_t overDeadline_ = 0;
};
}  // namespace fx::device
