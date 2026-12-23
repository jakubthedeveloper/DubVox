#include "dsp/limiter.h"

#include <algorithm>
#include <cmath>

#include "dsp/smoother.h"
#include "fx_config.h"
#include "fx_hot.h"

namespace fx::dsp {
using fx::limiter::LIMITER_UPDATE_FRAMES;

Limiter::Limiter(float threshold)
    : threshold_(threshold),
      attackShare_(1.0f - onePoleKeepPerFrame(fx::limiter::LIMITER_ATTACK_MS)),
      releaseKeep_(std::pow(onePoleKeepPerFrame(fx::limiter::LIMITER_RELEASE_MS),
                            static_cast<float>(LIMITER_UPDATE_FRAMES))),
      envelope_(threshold),
      framesToUpdate_(LIMITER_UPDATE_FRAMES) {}

FX_HOT float Limiter::process(float x) {
    observe(x);
    gain_ += attackShare_ * (targetGain_ - gain_);
    return gain_ * x;
}

// NaN fails the comparison, so it never reaches the envelope.
FX_HOT void Limiter::observe(float x) {
    const float magnitude = std::fabs(x);
    if (magnitude > peak_) peak_ = magnitude;
    if (--framesToUpdate_ > 0) return;
    updateTargetGain();
    peak_ = 0.0f;
    framesToUpdate_ = LIMITER_UPDATE_FRAMES;
}

// The feedforward peak limiter's gain computer (Zoelzer, DAFX, ch. 4), once per LIMITER_UPDATE_FRAMES frames.
FX_HOT void Limiter::updateTargetGain() {
    const float heldPeak = std::min(peak_, fx::limiter::LIMITER_LOUDEST_PEAK);
    envelope_ = std::max({heldPeak, envelope_ * releaseKeep_, threshold_});
    targetGain_ = envelope_ > threshold_ ? threshold_ / envelope_ : 1.0f;
}
}  // namespace fx::dsp
