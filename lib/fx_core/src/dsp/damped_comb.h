#pragma once
#include <cstddef>

#include "dsp/delay_line.h"

namespace fx::dsp {
// A feedback comb with a one-pole damping low-pass in its loop (Moorer). Its output is the delayed signal, so the
// first output comes `delayFrames` after the input. Memory from outside; a delay of M frames needs
// DelayLine::framesToHold(M) frames. A delay longer than the memory holds is shortened to the longest it holds;
// on empty memory (null or 0 frames) it gives 0.
class DampedComb {
 public:
    DampedComb(float* memory, size_t frames, size_t delayFrames);

    // Below 1 for a decaying comb.
    void setFeedback(float feedback);
    // 0..1, the share of the previous damped value kept: 0 is no damping.
    void setDamping(float damping);
    float process(float x);

 private:
    DelayLine line_;
    size_t delayFrames_;
    float feedback_ = 0.0f;
    float damping_ = 0.0f;
    float damped_ = 0.0f;
};
}  // namespace fx::dsp
