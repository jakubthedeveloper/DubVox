#include "dsp/one_pole_highpass.h"

#include "fx_hot.h"

namespace fx::dsp {
void OnePoleHighpass::setCornerHz(float hz) { lowpass_.setCornerHz(hz); }

// The TPT one-pole's high-pass output is the input minus its low-pass output (Zavalishin, The Art of VA Filter Design,
// ch. 3): |H| = w / sqrt(w^2 + wc^2) on the prewarped axis, at most 1. The state is the low-pass's, flushed there.
FX_HOT float OnePoleHighpass::process(float input) { return input - lowpass_.process(input); }
}  // namespace fx::dsp
