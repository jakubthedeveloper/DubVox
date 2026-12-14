#pragma once
#include "dsp/one_pole_lowpass.h"

namespace fx::effects {
// FILTER and FOCUS, a placeholder until the final filter: one low-pass at the FILTER corner, blended in by FOCUS.
// At focus 0 the output is the input exactly, at focus 1 the low-pass alone; it never boosts.
class FocusFilter {
 public:
    // Once per block. `focus` is 0..1.
    void set(float filterHz, float focus);
    float process(float input);

 private:
    fx::dsp::OnePoleLowpass lowpass_;
    float focus_ = 0.0f;
};
}  // namespace fx::effects
