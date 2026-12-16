#pragma once
#include "dsp/smoother.h"
#include "dsp/svf.h"

namespace fx::effects {
// The most a sample peak can grow through TONE. A steady sine never gains, but an edge can: the output's impulse
// response, (1 - amount) plus amount times the Butterworth high-pass's, sums in magnitude to at most about 2.43 (the
// high-pass's at the lowest corner; less at higher corners).
inline constexpr float TONE_PEAK_GAIN_BOUND = 2.5f;

// TONE: a two-pole Butterworth high-pass on one knob, blended with its input by the amount. Flat at amount 0 (the
// output is the input exactly), cutting more of the low end as the amount and the corner go up, 12 dB per octave
// below the corner at the full amount. It only cuts: never a boost. Both settings glide to within 1 % over
// TONE_SMOOTHING_MS.
class ToneFilter {
 public:
    // Once per block; the first call takes effect at once, later ones glide. The corner is kept between
    // TONE_AT_KNOB_MIN_HZ and TONE_AT_KNOB_MAX_HZ (NaN gives the minimum), the amount between 0 and 1 (NaN gives 0).
    void set(float toneHz, float amount);
    float process(float input);

 private:
    // One setting's glide: two one-pole smoothers in a row, so a jump of the knob starts the glide without a kink in
    // its slope. TONE 1 leaves a low voice near silence, and a one-pole's kink against that silence is a click.
    class Glide {
     public:
        Glide();
        void setTarget(float target);
        float next();

     private:
        fx::dsp::Smoother first_;
        fx::dsp::Smoother second_;
    };

    void followCorner();

    fx::dsp::Svf highpass_;
    Glide cornerHz_;
    Glide amount_;
    // Counts down to the next update of the Svf coefficients; 0 updates them on the next sample.
    int framesToCornerUpdate_ = 0;
};
}  // namespace fx::effects
