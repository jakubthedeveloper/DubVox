#pragma once
#include <cstddef>

#include "effects/fx_memory.h"

namespace fx::effects {
// The effects chain that turns the voice into the wet signal. Still empty: it makes silence.
class WetChain {
 public:
    explicit WetChain(FxMemory memory);
    WetChain(const WetChain&) = delete;
    WetChain& operator=(const WetChain&) = delete;

    // frames <= fx::audio::BLOCK_FRAMES; `voice` and `wet` do not overlap.
    void process(const float* voice, float* wet, size_t frames);

 private:
    // Unused until the delay arrives; its buffer is taken from here.
    FxMemory memory_;
};
}  // namespace fx::effects
