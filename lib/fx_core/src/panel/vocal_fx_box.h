#pragma once
#include <cstddef>

#include "effects/fx_memory.h"
#include "effects/wet_chain.h"
#include "panel/panel_state.h"

namespace fx::panel {
// The top level of the FX core: the panel and a block of voice in, a block of wet signal out.
// The box is wet only; the dry voice never passes through it.
class VocalFxBox {
 public:
    explicit VocalFxBox(fx::effects::FxMemory memory);
    VocalFxBox(const VocalFxBox&) = delete;
    VocalFxBox& operator=(const VocalFxBox&) = delete;

    // Once per block, before the block is processed.
    void setPanel(const PanelState& panel);

    // frames <= fx::audio::BLOCK_FRAMES; `voice` and `wet` do not overlap.
    void process(const float* voice, float* wet, size_t frames);

 private:
    PanelState panel_;
    fx::effects::WetChain chain_;
};
}  // namespace fx::panel
