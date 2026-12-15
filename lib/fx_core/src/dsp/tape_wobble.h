#pragma once
#include <cstdint>

#include "dsp/one_pole_lowpass.h"
#include "dsp/quadrature_oscillator.h"
#include "dsp/xorshift_noise.h"

namespace fx::dsp {
// Wow and flutter: the relative deviation of the tape speed from the motor speed, frame by frame (0.002 is 0.2 %
// faster). The sum of a slow sine (wow), a faster sine (flutter) and drift, white noise through a one-pole low-pass,
// scaled so its standard deviation is a third of its depth and kept within its depth. The drift makes the wow
// irregular, so no two repeats are alike; its noise is seeded, so every run repeats exactly.
// Preconditions (TapeDelay keeps its settings so): every depth at least 0, every rate above 0.
class TapeWobble {
 public:
    struct Settings {
        float wowDepth;
        float wowRateHz;
        float flutterDepth;
        float flutterRateHz;
        float driftDepth;
        float driftHz;
    };

    TapeWobble(const Settings& settings, uint32_t seed);

    // One frame: the speed deviation of this frame; |result| <= the sum of the three depths, exactly 0 when all are 0.
    float next();

 private:
    float drift();

    QuadratureOscillator wow_;
    QuadratureOscillator flutter_;
    XorshiftNoise noise_;
    // Its state is flushed to exact 0 (OnePoleLowpass).
    OnePoleLowpass driftLowpass_;
    float wowDepth_;
    float flutterDepth_;
    float driftDepth_;
    float driftScale_;
    float depthSum_;
};
}  // namespace fx::dsp
