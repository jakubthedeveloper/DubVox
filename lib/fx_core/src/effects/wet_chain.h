#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

#include "effects/fx_memory.h"
#include "effects/fx_parameters.h"
#include "effects/output_stage.h"
#include "effects/plate_reverb.h"
#include "effects/reverb_handoff.h"
#include "effects/tape_character.h"
#include "effects/tape_delay.h"
#include "effects/tone_filter.h"

namespace fx::effects {
// The effects chain that turns the voice into the wet signal (spec section 4): the voice into the delay (which owns
// SEND, the feedback loop and LEVEL), the repeats through TONE, the toned repeats and the toned voice into the reverb,
// and the repeats and the reverb through the output stage. The reverb is REVERB_LATENCY_BLOCKS blocks behind the repeats,
// so that another CPU core can run the plate; its output goes only to the output stage, so no loop crosses the cores.
class WetChain {
 public:
    // The tape character goes to the delay, once.
    WetChain(FxMemory memory, const TapeCharacter& character);
    WetChain(const WetChain&) = delete;
    WetChain& operator=(const WetChain&) = delete;

    // Once per block, before the block is processed. Each effect smooths its own settings; the first block's take
    // effect at once.
    void apply(const FxParameters& parameters);

    // Both parts of a block, on one core. frames <= fx::audio::BLOCK_FRAMES, the same for every block (the last one may
    // be shorter); `voice` and `wet` do not overlap.
    void process(const float* voice, float* wet, size_t frames);

    // The two parts apart, each called from one core only. The audio core: everything but the plate, once per block. The
    // reverb core: the oldest block waiting for the plate, false when none waits.
    void processAudio(const float* voice, float* wet, size_t frames);
    bool processReverb();
    // Blocks whose reverb was not ready in time (silent), since the start. Any context.
    uint32_t lateReverbBlocks() const { return handoff_.lateBlocks(); }

 private:
    float repeatsOf(float voice);
    float reverbInputOf(float repeats, float voice);

    TapeDelay delay_;
    // Two TONE filters with one setting, each with its own state.
    ToneFilter repeatTone_;
    ToneFilter voiceTone_;
    ReverbSettings reverbSettings_;
    // The reverb's input, then its output, of the block in process.
    std::array<float, fx::audio::BLOCK_FRAMES> reverbBlock_{};
    ReverbHandoff handoff_;
    PlateReverb plate_;  // the reverb core's
    OutputStage output_;
};
}  // namespace fx::effects
