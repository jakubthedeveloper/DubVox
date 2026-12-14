#pragma once
#include <cstddef>

#include "effects/fx_memory.h"
#include "effects/fx_parameters.h"
#include "effects/tape_delay.h"

namespace fx::effects {
// The effects chain that turns the voice into the wet signal: for now SEND into the delay, one repeat.
class WetChain {
 public:
    explicit WetChain(FxMemory memory);
    WetChain(const WetChain&) = delete;
    WetChain& operator=(const WetChain&) = delete;

    // Once per block, before the block is processed. The values take effect in a step (no smoothing yet).
    void apply(const FxParameters& parameters);

    // frames <= fx::audio::BLOCK_FRAMES; `voice` and `wet` do not overlap.
    void process(const float* voice, float* wet, size_t frames);

 private:
    float send(float voice) const;

    float sendGain_ = 0.0f;
    TapeDelay delay_;
};
}  // namespace fx::effects
