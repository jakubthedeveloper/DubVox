#include "effects/focus_filter.h"

namespace fx::effects {
void FocusFilter::set(float filterHz, float focus) {
    lowpass_.setCornerHz(filterHz);
    focus_ = focus;
}

// A crossfade between the input and the low-pass: at focus 0 the added term is exactly 0, and since |H| <= 1,
// |(1 - f) + f H| <= 1 for f in 0..1, so it never boosts. The low-pass runs at every focus so its state is ready.
float FocusFilter::process(float input) {
    const float lowpass = lowpass_.process(input);
    return input + focus_ * (lowpass - input);
}
}  // namespace fx::effects
