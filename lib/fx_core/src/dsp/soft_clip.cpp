#include "dsp/soft_clip.h"

#include <cmath>

#include "fx_hot.h"

namespace fx::dsp {
// Above the knee: k + (c - k) tanh((|x| - k) / (c - k)). tanh starts with slope 1, so the slope is continuous at
// the knee, and tanh <= 1 keeps the result at or below the ceiling. tanhf runs only here, above the knee.
FX_HOT float SoftClip::bent(float magnitude) const { return knee_ + span_ * std::tanh((magnitude - knee_) * reciprocalSpan_); }

// A tanh saturator above an exactly linear region: the output curve of spec section 6.
// NaN fails the comparison and passes through, so it stays NaN.
FX_HOT float SoftClip::process(float x) const {
    const float magnitude = std::fabs(x);
    if (!(magnitude > knee_)) return x;
    return std::copysign(bent(magnitude), x);
}
}  // namespace fx::dsp
