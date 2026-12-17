#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "effects/fx_memory.h"
#include "effects/plate_reverb.h"

namespace fx::test {
// Owns the pieces of a plate's memory, each of the frames the plate needs for it, every cell set to `fill`. Not
// copyable: a plate keeps pointing at these pieces.
class ReverbMemory {
 public:
    explicit ReverbMemory(float fill = 0.0f);
    ReverbMemory(const ReverbMemory&) = delete;
    ReverbMemory& operator=(const ReverbMemory&) = delete;

    fx::effects::PlateReverb::Memory pieces();
    // Whether every cell of every piece is exactly `value`.
    bool everyCellIs(float value) const;

 private:
    std::array<std::vector<float>, fx::effects::PlateReverb::MEMORY_PIECES> pieces_;
};

// Owns the buffers of one box and gives the FxMemory that points at them. Not copyable: a box keeps
// pointing at these buffers.
class BoxMemory {
 public:
    BoxMemory();
    BoxMemory(const BoxMemory&) = delete;
    BoxMemory& operator=(const BoxMemory&) = delete;

    fx::effects::FxMemory memory();

 private:
    std::vector<float> delayBuffer_;
    std::vector<uint32_t> delayPositions_;
    ReverbMemory reverb_;
};
}  // namespace fx::test
