#pragma once
#include <cstddef>

#include "effects/fx_memory.h"
#include "effects/fx_parameters.h"
#include "effects/output_stage.h"
#include "effects/plate_reverb.h"
#include "effects/tape_character.h"
#include "effects/tape_delay.h"
#include "effects/tone_filter.h"

namespace fx::effects {
// The effects chain that turns the voice into the wet signal (spec section 4): the voice into the delay (which owns
// SEND, the feedback loop and LEVEL), the repeats through TONE, the toned repeats and the toned voice into the reverb,
// and the repeats and the reverb through the output stage.
class WetChain {
 public:
    // The tape character goes to the delay, once.
    WetChain(FxMemory memory, const TapeCharacter& character);
    WetChain(const WetChain&) = delete;
    WetChain& operator=(const WetChain&) = delete;

    // Once per block, before the block is processed. Each effect smooths its own settings; the first block's take
    // effect at once.
    void apply(const FxParameters& parameters);

    // frames <= fx::audio::BLOCK_FRAMES; `voice` and `wet` do not overlap.
    void process(const float* voice, float* wet, size_t frames);

 private:
    float repeatsOf(float voice);
    float reverbOf(float repeats, float voice);

    TapeDelay delay_;
    // Two TONE filters with one setting, each with its own state.
    ToneFilter repeatTone_;
    ToneFilter voiceTone_;
    PlateReverb plate_;
    OutputStage output_;
};
}  // namespace fx::effects
