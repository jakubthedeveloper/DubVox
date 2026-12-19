#include "effects/tone_filter.h"

#include <algorithm>

#include "fx_config.h"
#include "fx_hot.h"

namespace fx::effects {
namespace {
// A NaN corner gives the minimum: a corner at 0 Hz would freeze the Svf's states and leave a DC offset.
FX_HOT float cornerKeptInRange(float toneHz) {
    if (!(toneHz > fx::tone::TONE_AT_KNOB_MIN_HZ)) return fx::tone::TONE_AT_KNOB_MIN_HZ;
    return std::min(toneHz, fx::tone::TONE_AT_KNOB_MAX_HZ);
}

// NaN gives 0: no resonance.
FX_HOT float resonanceKeptInRange(float resonance) { return resonance > 0.0f ? std::min(resonance, 1.0f) : 0.0f; }

// The Q of the high-pass for a resonance of 0..1: from the Butterworth's to TONE_Q_AT_RESONANCE_PEAK.
constexpr float BUTTERWORTH_Q = 0.70710678118f;
FX_HOT float qFor(float resonance) {
    return BUTTERWORTH_Q + resonance * (fx::tone::TONE_Q_AT_RESONANCE_PEAK - BUTTERWORTH_Q);
}

// NaN gives 0: flat.
FX_HOT float amountKeptInRange(float amount) { return amount > 0.0f ? std::min(amount, 1.0f) : 0.0f; }

// (1 - amount) input + amount highpass. A convex mix of the input and a high-pass that is never above 1 is never above
// 1 at any frequency: TONE never boosts. At amount 0 it is the input itself, bit for bit (-0 stays -0, which
// input + 0 * (...) would not keep).
FX_HOT float blended(float input, float highpass, float amount) {
    return amount > 0.0f ? input + amount * (highpass - input) : input;
}
}  // namespace

ToneFilter::ToneFilter() : cornerHz_(fx::tone::TONE_AT_KNOB_MIN_HZ), amount_(0.0f), resonance_(0.0f) {
    cornerHz_.setTimeMs(fx::tone::TONE_SMOOTHING_MS, fx::tone::TONE_COEFFICIENT_FRAMES);
    amount_.setTimeMs(fx::tone::TONE_SMOOTHING_MS);
    resonance_.setTimeMs(fx::tone::TONE_SMOOTHING_MS, fx::tone::TONE_COEFFICIENT_FRAMES);
}

FX_HOT void ToneFilter::set(float toneHz, float amount, float resonance) {
    resonance_.setTarget(resonanceKeptInRange(resonance));
    cornerHz_.setTarget(cornerKeptInRange(toneHz));
    amount_.setTarget(amountKeptInRange(amount));
}

// The Svf runs at every amount, so its states are ready when the amount leaves 0.
FX_HOT float ToneFilter::process(float input) {
    followCorner();
    highpass_.process(input);
    return blended(input, highpass_.highpass(), amount_.next());
}

// The corner glide steps only when the Svf takes its value (a tan), every TONE_COEFFICIENT_FRAMES frames; the Svf
// holds it between. The trapezoidal SVF stays stable while its corner moves (Wishnick, "Time-varying filters for
// musical applications", DAFx 2014). The first sample after construction takes it, so the first panel is heard at
// once.
FX_HOT void ToneFilter::followCorner() {
    if (framesToCornerUpdate_ == 0) {
        highpass_.setCornerHz(cornerHz_.next(), qFor(resonance_.next()));
        framesToCornerUpdate_ = fx::tone::TONE_COEFFICIENT_FRAMES;
    }
    --framesToCornerUpdate_;
}
}  // namespace fx::effects
