#include "effects/clip_meter.h"

#include <algorithm>
#include <cmath>

#include "fx_hot.h"

namespace fx::effects {
namespace {
// The index of the last sample above the threshold, or `frames` when none is; false for NaN.
FX_HOT size_t lastPassingFrame(const float* input, size_t frames) {
    for (size_t frame = frames; frame > 0; --frame) {
        if (std::fabs(input[frame - 1]) > fx::clip::CLIP_THRESHOLD) return frame - 1;
    }
    return frames;
}

// The hold restarts from the peak: what counts is the distance from the last passing sample to the block's last
// frame. A block longer than the hold can put that distance past it, so it is clamped, like the silent case.
FX_HOT uint32_t framesFromPeakToBlockEnd(size_t frames, size_t lastPass) {
    return static_cast<uint32_t>(std::min<size_t>(frames - 1 - lastPass, fx::clip::CLIP_HOLD_FRAMES));
}

FX_HOT uint32_t saturatingAdd(uint32_t framesSince, size_t frames) {
    const size_t room = fx::clip::CLIP_HOLD_FRAMES - framesSince;
    return frames >= room ? fx::clip::CLIP_HOLD_FRAMES : framesSince + static_cast<uint32_t>(frames);
}
}  // namespace

FX_HOT void ClipMeter::observe(const float* input, size_t frames) {
    const size_t lastPass = lastPassingFrame(input, frames);
    if (lastPass == frames) {
        framesSinceLastPass_ = saturatingAdd(framesSinceLastPass_, frames);
        return;
    }
    framesSinceLastPass_ = framesFromPeakToBlockEnd(frames, lastPass);
}

FX_HOT bool ClipMeter::isLit() const { return framesSinceLastPass_ < fx::clip::CLIP_HOLD_FRAMES; }
}  // namespace fx::effects
