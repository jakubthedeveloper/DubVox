#pragma once
#include "dsp/smoother.h"
#include "dsp/svf.h"

namespace fx::effects {
// TONE: a two-pole Butterworth high-pass on one knob, blended with its input by the amount. Flat at amount 0 (the
// output is the input exactly), cutting more of the low end as the amount and the corner go up, 12 dB per octave
// below the corner at the full amount. It only cuts: never a boost (a sample peak can still grow, up to
// TONE_PEAK_GAIN_BOUND). Both settings glide to within 1 % over TONE_SMOOTHING_MS, without a kink at the start: TONE 1
// leaves a low voice near silence, and a glide's kink against that silence is a click.
class ToneFilter {
 public:
    // Before the first `set` it is flat, its high-pass running at the lowest corner.
    ToneFilter();

    // Once per block; the first call takes effect at once, later ones glide. The corner is kept between
    // TONE_AT_KNOB_MIN_HZ and TONE_AT_KNOB_MAX_HZ (NaN gives the minimum), the amount between 0 and 1 (NaN gives 0).
    void set(float toneHz, float amount);
    float process(float input);

 private:
    void followCorner();

    fx::dsp::Svf highpass_;
    // Stepped only when the Svf takes the corner, every TONE_COEFFICIENT_FRAMES frames.
    fx::dsp::TwoStageSmoother cornerHz_;
    fx::dsp::TwoStageSmoother amount_;
    // Counts down to the next update of the Svf coefficients; 0 updates them on the next sample.
    int framesToCornerUpdate_ = 0;
};
}  // namespace fx::effects
