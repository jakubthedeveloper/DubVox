#include "dsp/loop_saturation.h"

#include <algorithm>
#include <cmath>

namespace fx::dsp {
namespace {
// Where each curve meets the ceiling, as a share of it.
constexpr float CUBIC_FLAT_FROM = 1.5f;
constexpr float RATIONAL_TANH_FLAT_FROM = 3.0f;
// y = x - (4 / 27) x^3 / c^2: the cubic soft clipper t - t^3 / 3 (Smith, "Physical Audio Signal Processing") with
// t = x / (1.5 c), scaled by 1.5 c: (1.5 c) t^3 / 3 = x^3 / (3 (1.5 c)^2) = (4 / 27) x^3 / c^2. This 27 comes from the
// 1.5, not from the rational tanh below. Slope 1 - 3 (4 / 27) u^2 is 0 at u = 1.5, where y = 1.5 c - 0.5 c = c.
constexpr float CUBIC_NUMERATOR = 4.0f;
constexpr float CUBIC_DENOMINATOR = 27.0f;
// The rational tanh u (27 + u^2) / (27 + 9 u^2) (the "rational tanh approximation" of the musicdsp.org code archive, a
// Pade-type fit of tanh); slope (u^2 - 9)^2 / (9 (3 + u^2)^2), 1 at 0 and 0 at |u| = 3, where it reaches 1.
constexpr float PADE_CONSTANT = 27.0f;
constexpr float PADE_SQUARE_WEIGHT = 9.0f;
// Where the rational tanh switches to the form that is exactly monotonic in float near its flat point: |u| = 1.5, where
// the slope is still 0.18, so the two forms' rounding (a few ulps) is far below the rise between neighbouring inputs.
constexpr float RATIONAL_TANH_NEAR_THE_CEILING_FROM = 1.5f;

// Beyond the flat point: the ceiling with the sign of x. NaN fails the comparison and stays NaN.
float saturatedOrNan(float x, float magnitude, float flatFrom, float ceiling) {
    return magnitude >= flatFrom ? std::copysign(ceiling, x) : x;
}
}  // namespace

// x (1 - 4 x^2 / (27 c^2)): the factor is in [2/3, 1] below the flat point, so |y| <= |x| holds in float (a product
// with a factor at most 1 never rounds above the other factor), and x and -x give exactly opposite results. Rounding
// could put y a hair above c near the flat point: the clamp comes last.
float cubicSaturation(float x, float ceiling) {
    const float magnitude = std::fabs(x);
    const float flatFrom = CUBIC_FLAT_FROM * ceiling;
    if (!(magnitude < flatFrom)) return saturatedOrNan(x, magnitude, flatFrom, ceiling);
    const float shrink = CUBIC_NUMERATOR * (x * x) / (CUBIC_DENOMINATOR * ceiling * ceiling);
    return std::clamp(x * (1.0f - shrink), -ceiling, ceiling);
}

// c u (27 + u^2) / (27 + 9 u^2) with u = x / c. Below |u| = 1.5 it is computed as x (27 + u^2) / (27 + 9 u^2) with the
// ratio first: the ratio is at most 1 in float (its numerator rounds to at most its denominator), so |y| <= |x|. Each
// of its roundings may go either way, so between adjacent floats it is non-decreasing only to within about 3 ulp(c).
// From |u| = 1.5 to the flat point it is the same curve as c (1 - (3 - |u|)^3 / (27 + 9 u^2)): there the first form
// would round by up to about 2 ulps of c either way where the curve is flat, so it could step back over many inputs;
// in the second every operation is monotonic in |u|, so it is exactly monotonic in float, and |y| <= c < |x| there.
float rationalTanhSaturation(float x, float ceiling) {
    const float magnitude = std::fabs(x);
    const float flatFrom = RATIONAL_TANH_FLAT_FROM * ceiling;
    if (!(magnitude < flatFrom)) return saturatedOrNan(x, magnitude, flatFrom, ceiling);
    const float u = magnitude / ceiling;
    const float denominator = PADE_CONSTANT + PADE_SQUARE_WEIGHT * (u * u);
    if (u < RATIONAL_TANH_NEAR_THE_CEILING_FROM) {
        const float ratio = (PADE_CONSTANT + u * u) / denominator;
        return std::clamp(x * ratio, -ceiling, ceiling);
    }
    const float toTheFlatPoint = RATIONAL_TANH_FLAT_FROM - u;
    const float shortfall = toTheFlatPoint * toTheFlatPoint * toTheFlatPoint / denominator;
    return std::copysign(std::min(ceiling * (1.0f - shortfall), ceiling), x);
}
}  // namespace fx::dsp
