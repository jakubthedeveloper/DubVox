#include "dsp/tape_wobble.h"

#include <algorithm>
#include <cmath>

#include "fx_config.h"
#include "fx_hot.h"

namespace fx::dsp {
namespace {
constexpr float PI = 3.14159265358979f;
constexpr float SAMPLE_RATE_HZ = static_cast<float>(fx::audio::SAMPLE_RATE_HZ);
// The variance of noise uniform in [-1, 1).
constexpr float UNIFORM_NOISE_VARIANCE = 1.0f / 3.0f;
// The drift's standard deviation is this share of its depth, so the clamp at the depth (3 sigma) rarely bites.
constexpr float DRIFT_SIGMAS_IN_DEPTH = 3.0f;

// The noise power gain of the TPT one-pole low-pass (OnePoleLowpass): H(z) = G (1 + z^-1) / (1 - p z^-1) with
// G = g / (1 + g), p = (1 - g) / (1 + g), g = tan(pi fc / fs) (Zavalishin, The Art of VA Filter Design, ch. 3); the
// sum of its squared impulse response is G^2 (1 + (1 + p) / (1 - p)) = G.
float onePoleNoiseGain(float cornerHz) {
    const float g = std::tan(PI * cornerHz / SAMPLE_RATE_HZ);
    return g / (1.0f + g);
}

// depth / 3 over the standard deviation of the low-passed noise; 0 when the low-pass passes nothing.
float driftScaleFor(float depth, float cornerHz) {
    const float noiseDeviation = std::sqrt(UNIFORM_NOISE_VARIANCE * onePoleNoiseGain(cornerHz));
    return noiseDeviation > 0.0f ? depth / (DRIFT_SIGMAS_IN_DEPTH * noiseDeviation) : 0.0f;
}
}  // namespace

TapeWobble::TapeWobble(const Settings& settings, uint32_t seed)
    : noise_(seed),
      wowDepth_(settings.wowDepth),
      flutterDepth_(settings.flutterDepth),
      driftDepth_(settings.driftDepth),
      driftScale_(driftScaleFor(settings.driftDepth, settings.driftHz)),
      depthSum_(settings.wowDepth + settings.flutterDepth + settings.driftDepth) {
    wow_.setRateHz(settings.wowRateHz);
    flutter_.setRateHz(settings.flutterRateHz);
    driftLowpass_.setCornerHz(settings.driftHz);
}

// Low-passed white noise, scaled and kept within its depth.
FX_HOT float TapeWobble::drift() {
    return std::clamp(driftScale_ * driftLowpass_.process(noise_.next()), -driftDepth_, driftDepth_);
}

// The clamp comes last, so rounding in the sum never takes the deviation past the depths. With every depth 0 the work
// is skipped: the result would be 0 anyway.
FX_HOT float TapeWobble::next() {
    if (depthSum_ == 0.0f) return 0.0f;
    const float deviation = wowDepth_ * wow_.next() + flutterDepth_ * flutter_.next() + drift();
    return std::clamp(deviation, -depthSum_, depthSum_);
}
}  // namespace fx::dsp
