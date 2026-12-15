#pragma once
#include <cstdint>

#include "dsp/xorshift_noise.h"

namespace fx::dsp {
// Tape hiss under the repeats: seeded white noise at a linear peak `level`, scaled by a gate that follows the peak of
// the repeats (instant attack, a one-pole release over HISS_GATE_RELEASE_MS). Repeats at HISS_GATE_FULL_ENVELOPE or
// above get the full hiss; below it the hiss falls with them, so it is at most level / HISS_GATE_FULL_ENVELOPE times
// the envelope. Once the repeats have been 0 long enough the envelope is exact 0, and so is the hiss.
class GatedHiss {
 public:
    GatedHiss(float level, uint32_t seed);

    // One frame: follows |repeat| and gives this frame's hiss.
    float next(float repeat);

 private:
    XorshiftNoise noise_;
    float level_;
    // The share of the envelope kept per frame while the repeats are below it.
    float release_;
    // Fed back: flushed to exact 0.
    float envelope_ = 0.0f;
};
}  // namespace fx::dsp
