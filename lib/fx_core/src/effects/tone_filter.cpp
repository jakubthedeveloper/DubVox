#include "effects/tone_filter.h"

#include <algorithm>

#include "fx_config.h"

namespace fx::effects {
namespace {
// A NaN corner gives the minimum: a corner at 0 Hz would freeze the low-pass state and leave a DC offset.
float cornerKeptInRange(float toneHz) {
    if (!(toneHz > fx::tone::TONE_AT_KNOB_MIN_HZ)) return fx::tone::TONE_AT_KNOB_MIN_HZ;
    return std::min(toneHz, fx::tone::TONE_AT_KNOB_MAX_HZ);
}

// NaN gives 0: flat.
float amountKeptInRange(float amount) { return amount > 0.0f ? std::min(amount, 1.0f) : 0.0f; }
}  // namespace

void ToneFilter::set(float toneHz, float amount) {
    lowpass_.setCornerHz(cornerKeptInRange(toneHz));
    amount_ = amountKeptInRange(amount);
}

// With a one-pole TPT low-pass, input - lowpass is exactly its complementary high-pass, so this is a blend of the
// input and the high-pass. |1 - amount H| is at most 1 for amount in 0..1: it never boosts. At amount 0 the
// subtracted term is exactly 0. The low-pass runs at every amount so its state is ready.
float ToneFilter::process(float input) {
    const float lowpass = lowpass_.process(input);
    return input - amount_ * lowpass;
}
}  // namespace fx::effects
