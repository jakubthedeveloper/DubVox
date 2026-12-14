#pragma once

namespace fx::dsp {
// A soft clip: exactly the identity up to the knee, then a tanh bend that approaches the ceiling without ever
// going above it, with no corner at the knee. Odd and rising; NaN stays NaN.
//
// Precondition: ceiling / 2 <= knee < ceiling. Then ceiling - knee is exact in float (Sterbenz lemma), so
// knee + (ceiling - knee) * t is at most the ceiling for every t <= 1, rounding included.
class SoftClip {
 public:
    constexpr SoftClip(float knee, float ceiling)
        : knee_(knee), span_(ceiling - knee), reciprocalSpan_(1.0f / (ceiling - knee)) {}

    float process(float x) const;

 private:
    float bent(float magnitude) const;

    float knee_;
    float span_;
    float reciprocalSpan_;
};
}  // namespace fx::dsp
