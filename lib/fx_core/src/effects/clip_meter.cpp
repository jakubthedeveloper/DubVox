#include "effects/clip_meter.h"

#include <cmath>

namespace fx::effects {
namespace {
// The index of the last sample above the threshold, or `frames` when none is; false for NaN.
size_t lastPassingFrame(const float* input, size_t frames) {
    for (size_t frame = frames; frame > 0; --frame) {
        if (std::fabs(input[frame - 1]) > fx::clip::CLIP_THRESHOLD) return frame - 1;
    }
    return frames;
}

uint32_t saturatingAdd(uint32_t framesSince, size_t frames) {
    const size_t room = fx::clip::CLIP_HOLD_FRAMES - framesSince;
    return frames >= room ? fx::clip::CLIP_HOLD_FRAMES : framesSince + static_cast<uint32_t>(frames);
}
}  // namespace

void ClipMeter::observe(const float* input, size_t frames) {
    const size_t lastPass = lastPassingFrame(input, frames);
    if (lastPass == frames) {
        framesSinceLastPass_ = saturatingAdd(framesSinceLastPass_, frames);
        return;
    }
    // The passing sample is the last frame of its own count: frames after it, up to the block's last frame.
    framesSinceLastPass_ = static_cast<uint32_t>(frames - 1 - lastPass);
}

bool ClipMeter::isLit() const { return framesSinceLastPass_ < fx::clip::CLIP_HOLD_FRAMES; }
}  // namespace fx::effects
