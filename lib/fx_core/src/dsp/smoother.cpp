#include "dsp/smoother.h"

#include <algorithm>
#include <cmath>

#include "dsp/flush_to_zero.h"
#include "dsp/frames.h"
#include "fx_config.h"
#include "fx_hot.h"

namespace fx::dsp {
namespace {
// ln(100): a one-pole is within 1 % of a step after ln(100) time constants.
constexpr float LN_OF_ONE_HUNDRED = 4.60517019f;
// The root of (1 + x) e^-x = 0.01: two equal one-poles in a row (a critically damped second order) are within 1 % of a
// step after this many time constants.
constexpr float TWO_STAGES_TIME_CONSTANTS_TO_ONE_PERCENT = 6.63835207f;
constexpr float SAMPLE_RATE_HZ = static_cast<float>(fx::audio::SAMPLE_RATE_HZ);
}  // namespace

// keep^N = 0.01 after N = T fs / 1000 samples: keep = exp(-ln(100) / N), the one-pole of an RC smoother sampled
// exactly (impulse invariance, e.g. Smith, Introduction to Digital Filters, "One-pole").
float onePoleKeepPerFrame(float msToWithinOnePercent) {
    return std::exp(-LN_OF_ONE_HUNDRED / (msToWithinOnePercent * SAMPLE_RATE_HZ / MS_PER_SECOND));
}

void Smoother::setTimeMs(float msToWithinOnePercent) {
    keep_ = msToWithinOnePercent > 0.0f ? onePoleKeepPerFrame(msToWithinOnePercent) : 0.0f;
}

FX_HOT void Smoother::reset(float value) {
    target_ = value;
    value_ = value;
    isSet_ = true;
}

FX_HOT void Smoother::setTarget(float target) {
    if (!isSet_) {
        reset(target);
        return;
    }
    target_ = target;
}

// target + keep (value - target): the distance shrinks by keep and keeps its sign, so the value never passes the
// target, also with rounding. The value is fed back, so it is flushed: towards 0 it ends in exact 0.
FX_HOT float Smoother::next() {
    value_ = flushToZero(target_ + keep_ * (value_ - target_));
    return value_;
}

FX_HOT float Smoother::value() const { return value_; }

TwoStageSmoother::TwoStageSmoother(float startValue) {
    first_.reset(startValue);
    second_.reset(startValue);
}

// Two equal one-poles in a row are within 1 % of a step after the root of (1 + x) e^-x = 0.01 time constants, x =
// 6.638, where one is after ln(100): each stage takes ln(100) / x of the time to its own 1 %. Stepped every N frames,
// each stage keeps keep^N per step, which is the keep per frame of a time N times shorter.
void TwoStageSmoother::setTimeMs(float msToWithinOnePercent, int framesPerStep) {
    const float stageMs = msToWithinOnePercent * (LN_OF_ONE_HUNDRED / TWO_STAGES_TIME_CONSTANTS_TO_ONE_PERCENT);
    const float stageMsPerStep = stageMs / static_cast<float>(std::max(framesPerStep, 1));
    first_.setTimeMs(stageMsPerStep);
    second_.setTimeMs(stageMsPerStep);
}

FX_HOT void TwoStageSmoother::setTarget(float target) {
    if (!isSet_) {
        first_.reset(target);
        second_.reset(target);
        isSet_ = true;
        return;
    }
    first_.setTarget(target);
}

// Each stage only moves towards its target and never past it, so the glide never overshoots either; a target of 0
// ends in exact 0 in both stages.
FX_HOT float TwoStageSmoother::next() {
    second_.setTarget(first_.next());
    return second_.next();
}

FX_HOT float TwoStageSmoother::value() const { return second_.value(); }
}  // namespace fx::dsp
