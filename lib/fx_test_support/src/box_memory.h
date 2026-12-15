#pragma once
#include <cstdint>
#include <vector>

#include "effects/fx_memory.h"

namespace fx::test {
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
    std::vector<float> reverbBuffer_;
};
}  // namespace fx::test
