#pragma once
#include <cstddef>

#include "effects/clip_meter.h"
#include "effects/fx_memory.h"
#include "effects/tape_character.h"
#include "effects/wet_chain.h"
#include "panel/panel_state.h"

namespace fx::panel {
// The top level of the FX core: the panel and a block of voice in, a block of wet signal out.
// The box is wet only; the dry voice never passes through it.
class VocalFxBox {
 public:
    // The device and the renders get the configured tape character; tests of exact samples build the box with
    // TapeCharacter::none().
    explicit VocalFxBox(fx::effects::FxMemory memory,
                        const fx::effects::TapeCharacter& character = fx::effects::TapeCharacter::configured());
    VocalFxBox(const VocalFxBox&) = delete;
    VocalFxBox& operator=(const VocalFxBox&) = delete;

    // Once per block, before the block is processed.
    void setPanel(const PanelState& panel);

    // frames <= fx::audio::BLOCK_FRAMES; `voice` and `wet` do not overlap.
    void process(const float* voice, float* wet, size_t frames);

    // Whether the CLIP LED should be lit, as of the end of the last process call: the voice at the input passed
    // CLIP_THRESHOLD in the last CLIP_HOLD_FRAMES. It does not depend on the panel. Audio-core only, in the context of process.
    bool clipIndicator() const;

 private:
    PanelState panel_;
    fx::effects::WetChain chain_;
    fx::effects::ClipMeter clipMeter_;
};
}  // namespace fx::panel
