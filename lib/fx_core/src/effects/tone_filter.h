#pragma once
#include "dsp/one_pole_lowpass.h"

namespace fx::effects {
// TONE, a placeholder until the final filter: a high-pass on one knob. Flat at amount 0 (the output is the input
// exactly), cutting more of the low end as the amount and the corner go up. It only cuts: never a boost.
class ToneFilter {
 public:
    // Once per block. The corner is kept between TONE_AT_KNOB_MIN_HZ and TONE_AT_KNOB_MAX_HZ (NaN gives the minimum),
    // the amount between 0 and 1 (NaN gives 0).
    void set(float toneHz, float amount);
    float process(float input);

 private:
    fx::dsp::OnePoleLowpass lowpass_;
    float amount_ = 0.0f;
};
}  // namespace fx::effects
