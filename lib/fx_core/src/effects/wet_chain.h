#pragma once
#include <cstddef>

#include "effects/focus_filter.h"
#include "effects/fx_memory.h"
#include "effects/fx_parameters.h"
#include "effects/output_stage.h"
#include "effects/plate_reverb.h"
#include "effects/tape_delay.h"

namespace fx::effects {
// The effects chain that turns the voice into the wet signal (spec section 4): SEND into the delay, the repeats
// through the filter, the filtered repeats and the filtered voice into the reverb, and the repeats and the reverb
// through the output stage.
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
    float repeatsOf(float voice);
    float reverbOf(float repeats, float voice);

    float sendGain_ = 0.0f;
    TapeDelay delay_;
    // Two filters with one setting, each with its own state.
    FocusFilter repeatFilter_;
    FocusFilter voiceFilter_;
    PlateReverb plate_;
    OutputStage output_;
};
}  // namespace fx::effects
