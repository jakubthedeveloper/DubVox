#include "dsp/loop_saturation.h"

#include <algorithm>
#include <cmath>

namespace fx::dsp {
// x (1 - bend x^2): below the flat point the factor is in [2/3, 1] (bend x^2 is never negative), so |y| <= |x| holds in
// float (a product with a factor at most 1 never rounds above the other factor), and x and -x give exactly opposite
// results. Rounding could put y a hair above c near the flat point: the clamp comes last. From the flat point on: the
// ceiling with the sign of x. NaN fails the first comparison and the second, and passes through unchanged as NaN.
float CubicSaturation::process(float x) const {
    const float magnitude = std::fabs(x);
    if (magnitude < flatFrom_) return std::clamp(x * (1.0f - bend_ * (x * x)), -ceiling_, ceiling_);
    if (magnitude >= flatFrom_) return std::copysign(ceiling_, x);
    return x;  // NaN only: it fails both comparisons
}
}  // namespace fx::dsp
