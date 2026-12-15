#pragma once

namespace fx::dsp {
// The cubic saturation of the delay loop (the tape's saturation), beside SoftClip's knee: y = x - 4 / (27 c^2) x^3 up
// to |x| = 1.5 c, where it reaches the ceiling c with slope 0, and c beyond. A soft third harmonic on every repeat,
// more as it gets louder. What the loop needs: odd, exactly 0 at 0, slope at most 1 everywhere (so it never turns a
// decay into a sustain), |f(x)| <= |x| exactly in float, never above the ceiling in magnitude; NaN gives NaN and
// +-infinity gives +-ceiling. Its coefficients are computed once, when it is built (at compile time for a constexpr
// curve): no division per sample. No state, no allocation.
class CubicSaturation {
 public:
    // `ceiling` above 0.
    constexpr explicit CubicSaturation(float ceiling)
        : ceiling_(ceiling),
          flatFrom_(FLAT_FROM_SHARE_OF_CEILING * ceiling),
          bend_(BEND_NUMERATOR / (BEND_DENOMINATOR * ceiling * ceiling)) {}

    float process(float x) const;

 private:
    // Where the curve meets the ceiling, as a share of it.
    static constexpr float FLAT_FROM_SHARE_OF_CEILING = 1.5f;
    // 4 / (27 c^2): the cubic soft clipper t - t^3 / 3 (Smith, "Physical Audio Signal Processing") with
    // t = x / (1.5 c), scaled by 1.5 c: (1.5 c) t^3 / 3 = x^3 / (3 (1.5 c)^2) = (4 / 27) x^3 / c^2. Its slope
    // 1 - 3 (4 / 27) u^2 is 0 at u = 1.5, where y = 1.5 c - 0.5 c = c.
    static constexpr float BEND_NUMERATOR = 4.0f;
    static constexpr float BEND_DENOMINATOR = 27.0f;

    float ceiling_;
    float flatFrom_;
    float bend_;
};
}  // namespace fx::dsp
