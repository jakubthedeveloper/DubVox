#include "dsp/allpass.h"

#include "dsp/flush_to_zero.h"
#include "fx_hot.h"

namespace fx::dsp {
Allpass::Allpass(float* memory, size_t frames, size_t delayFrames)
    : line_(memory, frames), delayFrames_(delayFrames) {}

void Allpass::setGain(float gain) { gain_ = gain; }

// The Schroeder allpass (Schroeder, "Natural sounding artificial reverberation", 1962): y = -g x + d, and
// x + g y goes into the line, so H = (-g + z^-M) / (1 - g z^-M). Read before write, so x is not yet in the line.
// The value written is fed back, so it is flushed: a silent tail ends in exact zeros.
FX_HOT float Allpass::process(float x) {
    if (line_.frames() == 0) return 0.0f;
    const float delayed = line_.readBeforeWrite(delayFrames_);
    const float y = delayed - gain_ * x;
    line_.write(flushToZero(x + gain_ * y));
    return y;
}
}  // namespace fx::dsp
