#pragma once
#include <cstddef>
#include <cstdint>

#include "fx_config.h"

namespace fx::effects {
// Watches the codec input and says whether the CLIP LED should be lit: from a sample above CLIP_THRESHOLD until
// CLIP_HOLD_FRAMES after the last such sample.
class ClipMeter {
 public:
    // Once per block, after the block.
    void observe(const float* input, size_t frames);
    // As of the end of the last observed block.
    bool isLit() const;

 private:
    // Frames from the last passing sample to the end of the last block, saturating at CLIP_HOLD_FRAMES: a new meter
    // reads off, and a long silence never wraps.
    uint32_t framesSinceLastPass_ = fx::clip::CLIP_HOLD_FRAMES;
};
}  // namespace fx::effects
