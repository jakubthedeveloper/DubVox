#include "effects/tone_filter.h"

#include <algorithm>

#include "fx_config.h"

namespace fx::effects {
namespace {
// ln(100): a one-pole is within 1 % of a step after ln(100) time constants.
constexpr float LN_OF_ONE_HUNDRED = 4.60517019f;
// Two equal one-poles in a row answer a step with 1 - (1 + x) e^-x after x time constants (a critically damped
// second-order step response); it is within 1 % at the root of (1 + x) e^-x = 0.01.
constexpr float GLIDE_TIME_CONSTANTS_TO_ONE_PERCENT = 6.63835207f;
// So each stage of a glide takes this share of TONE_SMOOTHING_MS to its own 1 %, and the pair is within 1 % of a
// step after TONE_SMOOTHING_MS.
constexpr float GLIDE_STAGE_SHARE_OF_SMOOTHING = LN_OF_ONE_HUNDRED / GLIDE_TIME_CONSTANTS_TO_ONE_PERCENT;

// A NaN corner gives the minimum: a corner at 0 Hz would freeze the Svf's states and leave a DC offset.
float cornerKeptInRange(float toneHz) {
    if (!(toneHz > fx::tone::TONE_AT_KNOB_MIN_HZ)) return fx::tone::TONE_AT_KNOB_MIN_HZ;
    return std::min(toneHz, fx::tone::TONE_AT_KNOB_MAX_HZ);
}

// NaN gives 0: flat.
float amountKeptInRange(float amount) { return amount > 0.0f ? std::min(amount, 1.0f) : 0.0f; }

// (1 - amount) input + amount highpass, written so that amount 0 returns the input bit for bit. A convex mix of the
// input and a high-pass that is never above 1 is never above 1 at any frequency: TONE never boosts.
float blended(float input, float highpass, float amount) { return input + amount * (highpass - input); }
}  // namespace

ToneFilter::Glide::Glide() {
    first_.setTimeMs(GLIDE_STAGE_SHARE_OF_SMOOTHING * fx::tone::TONE_SMOOTHING_MS);
    second_.setTimeMs(GLIDE_STAGE_SHARE_OF_SMOOTHING * fx::tone::TONE_SMOOTHING_MS);
}

// The first call sets both stages at once (each Smoother takes its first target at once); later the second stage's
// target is the first stage's value, renewed every sample.
void ToneFilter::Glide::setTarget(float target) {
    first_.setTarget(target);
    second_.setTarget(first_.value());
}

// Each stage only moves towards its target and never past it, so the glide never overshoots either; a target of 0
// ends in exact 0 in both stages.
float ToneFilter::Glide::next() {
    second_.setTarget(first_.next());
    return second_.next();
}

void ToneFilter::set(float toneHz, float amount) {
    cornerHz_.setTarget(cornerKeptInRange(toneHz));
    amount_.setTarget(amountKeptInRange(amount));
}

// The Svf runs at every amount, so its states are ready when the amount leaves 0.
float ToneFilter::process(float input) {
    followCorner();
    highpass_.process(input);
    return blended(input, highpass_.highpass(), amount_.next());
}

// The corner glides every sample, but the Svf takes it (a tan) only every TONE_COEFFICIENT_FRAMES frames and holds
// it between. The trapezoidal SVF stays stable while its corner moves (Wishnick, "Time-varying filters for musical
// applications", DAFx 2014). The first sample after construction takes it, so the first panel is heard at once.
void ToneFilter::followCorner() {
    const float cornerHz = cornerHz_.next();
    if (framesToCornerUpdate_ == 0) {
        highpass_.setCornerHz(cornerHz);
        framesToCornerUpdate_ = fx::tone::TONE_COEFFICIENT_FRAMES;
    }
    --framesToCornerUpdate_;
}
}  // namespace fx::effects
