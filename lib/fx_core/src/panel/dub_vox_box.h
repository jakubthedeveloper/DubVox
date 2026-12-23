#pragma once
#include <cstddef>
#include <cstdint>

#include "effects/clip_meter.h"
#include "effects/fx_memory.h"
#include "effects/tape_character.h"
#include "effects/wet_chain.h"
#include "panel/panel_state.h"

namespace fx::panel {
// The top level of the FX core: the panel and a block of voice in, a block of wet signal out.
// The box is wet only; the dry voice never passes through it.
class DubVoxBox {
 public:
    // The device and the renders get the configured tape character; tests of exact samples build the box with
    // TapeCharacter::none().
    explicit DubVoxBox(fx::effects::FxMemory memory,
                        const fx::effects::TapeCharacter& character = fx::effects::TapeCharacter::configured());
    DubVoxBox(const DubVoxBox&) = delete;
    DubVoxBox& operator=(const DubVoxBox&) = delete;

    // Once per block, before the block is processed.
    void setPanel(const PanelState& panel);

    // A whole block on one core: processAudio, then processReverb. frames <= fx::audio::BLOCK_FRAMES, the same for every
    // block (the last one may be shorter); `voice` and `wet` do not overlap.
    void process(const float* voice, float* wet, size_t frames);

    // The same split over two cores (WetChain): the audio core calls processAudio once per block, the reverb core
    // processReverb until it returns false. The output is the same as from process() while no reverb block is late.
    void processAudio(const float* voice, float* wet, size_t frames);
    bool processReverb();
    // Any context.
    uint32_t lateReverbBlocks() const { return chain_.lateReverbBlocks(); }

    // Whether the CLIP LED should be lit, as of the end of the last process or processAudio call: the voice at the input passed
    // CLIP_THRESHOLD in the last CLIP_HOLD_FRAMES. It does not depend on the panel. Audio-core only, in the context of process.
    bool clipIndicator() const;

 private:
    PanelState panel_;
    fx::effects::WetChain chain_;
    fx::effects::ClipMeter clipMeter_;
};
}  // namespace fx::panel
