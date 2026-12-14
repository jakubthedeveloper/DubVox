#include "dsp/damped_comb.h"

#include "dsp/flush_to_zero.h"

namespace fx::dsp {
DampedComb::DampedComb(float* memory, size_t frames, size_t delayFrames)
    : line_(memory, frames), delayFrames_(delayFrames) {}

void DampedComb::setFeedback(float feedback) { feedback_ = feedback; }

void DampedComb::setDamping(float damping) { damping_ = damping; }

// The low-pass feedback comb (Moorer, "About this reverberation business", 1979; the comb of Freeverb):
// damped = (1 - d) delayed + d damped, and x + g damped goes into the line. Read before write, so the current
// input is never part of the feedback. Both stored values are flushed, so a silent tail ends in exact zeros.
float DampedComb::process(float x) {
    const float delayed = line_.readBeforeWrite(delayFrames_);
    damped_ = flushToZero((1.0f - damping_) * delayed + damping_ * damped_);
    line_.write(flushToZero(x + feedback_ * damped_));
    return delayed;
}
}  // namespace fx::dsp
