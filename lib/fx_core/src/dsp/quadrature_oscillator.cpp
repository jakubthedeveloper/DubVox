#include "dsp/quadrature_oscillator.h"

#include <cmath>

#include "dsp/flush_to_zero.h"
#include "fx_config.h"
#include "fx_hot.h"

namespace fx::dsp {
namespace {
constexpr float TWO_PI = 6.28318530717959f;
constexpr float SAMPLE_RATE_HZ = static_cast<float>(fx::audio::SAMPLE_RATE_HZ);
constexpr float HALF = 0.5f;
constexpr float THREE_HALVES = 1.5f;
// Not a tuning value: how often the point is pulled back onto the circle. Between pulls its radius drifts by rounding,
// at most a few 1e-7 a frame, so under 1e-4 over these frames: far inside the 0.1 % the delay's wobble needs.
constexpr unsigned PULL_EVERY_FRAMES = 64;
}  // namespace

// cos(w) - 1 as -2 sin^2(w / 2): at the slow rates of wow cos(w) is 1 to within float's step there, so a rotation built
// on cos(w) itself would lose the turn's second-order term; this form keeps it to full relative precision.
void QuadratureOscillator::setRateHz(float hz) {
    const float w = TWO_PI * hz / SAMPLE_RATE_HZ;
    const float halfSine = std::sin(HALF * w);
    cosineMinusOne_ = -2.0f * halfSine * halfSine;
    sine_ = std::sin(w);
}

// The coupled-form rotation (e.g. Smith, "Digital Sinusoid Generators", CCRMA, the "2D rotation" oscillator), written
// as the point plus a small step. Every PULL_EVERY_FRAMES frames one Newton step of 1 / sqrt(r^2) around 1,
// g = (3 - r^2) / 2, pulls the point back onto the unit circle: the radius error shrinks from e to about 1.5 e^2, so
// rounding never adds up. The point is fed back from frame to frame, so both coordinates are flushed.
FX_HOT float QuadratureOscillator::next() {
    const float value = x_;
    const float x = x_ + (cosineMinusOne_ * x_ + sine_ * y_);
    const float y = y_ + (cosineMinusOne_ * y_ - sine_ * x_);
    x_ = flushToZero(x);
    y_ = flushToZero(y);
    if (++framesSincePull_ == PULL_EVERY_FRAMES) pullOntoTheCircle();
    return value;
}

FX_HOT void QuadratureOscillator::pullOntoTheCircle() {
    const float pull = THREE_HALVES - HALF * (x_ * x_ + y_ * y_);
    x_ = flushToZero(x_ * pull);
    y_ = flushToZero(y_ * pull);
    framesSincePull_ = 0;
}
}  // namespace fx::dsp
