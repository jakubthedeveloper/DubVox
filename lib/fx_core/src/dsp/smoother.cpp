#include "dsp/smoother.h"

#include <cmath>

#include "dsp/flush_to_zero.h"
#include "dsp/frames.h"
#include "fx_config.h"

namespace fx::dsp {
namespace {
// ln(100): a one-pole is within 1 % of a step after ln(100) time constants.
constexpr float LN_OF_ONE_HUNDRED = 4.60517019f;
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

void Smoother::reset(float value) {
    target_ = value;
    value_ = value;
    isSet_ = true;
}

void Smoother::setTarget(float target) {
    if (!isSet_) {
        reset(target);
        return;
    }
    target_ = target;
}

// target + keep (value - target): the distance shrinks by keep and keeps its sign, so the value never passes the
// target, also with rounding. The value is fed back, so it is flushed: towards 0 it ends in exact 0.
float Smoother::next() {
    value_ = flushToZero(target_ + keep_ * (value_ - target_));
    return value_;
}

float Smoother::value() const { return value_; }
}  // namespace fx::dsp
