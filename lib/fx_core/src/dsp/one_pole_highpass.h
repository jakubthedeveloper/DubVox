#pragma once
#include "dsp/one_pole_lowpass.h"

namespace fx::dsp {
// A one-pole high-pass in the topology-preserving-transform form: 0 at DC, -3 dB at the corner, gain 1 at fs / 2 and
// never above 1 anywhere.
class OnePoleHighpass {
 public:
    // Once per block, as OnePoleLowpass::setCornerHz (tan computed here; kept between 0 and
    // HIGHEST_CORNER_PER_SAMPLE_RATE of the sample rate; NaN counts as 0).
    void setCornerHz(float hz);
    float process(float input);

 private:
    OnePoleLowpass lowpass_;
};
}  // namespace fx::dsp
