#pragma once
#include <cstddef>

#include "dsp/delay_line.h"

namespace fx::dsp {
// A Schroeder allpass over a delay line: |H| = 1 at every frequency, an impulse gives -gain first.
// Memory from outside; a delay of M frames needs DelayLine::framesToHold(M) frames. A delay longer than the
// memory holds is shortened to the longest it holds; on empty memory (null or 0 frames) it gives 0.
class Allpass {
 public:
    Allpass(float* memory, size_t frames, size_t delayFrames);

    void setGain(float gain);
    float process(float x);

 private:
    DelayLine line_;
    size_t delayFrames_;
    float gain_ = 0.0f;
};
}  // namespace fx::dsp
