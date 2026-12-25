#include "dsp/limiter.h"

#include <algorithm>
#include <cmath>

#include "dsp/smoother.h"
#include "fx_config.h"
#include "fx_hot.h"

namespace fx::dsp {
using fx::limiter::LIMITER_UPDATE_FRAMES;

namespace {
constexpr size_t FRAMES_PER_PART_UPDATE =
    static_cast<size_t>(LIMITER_UPDATE_FRAMES) * static_cast<size_t>(fx::limiter::LIMITER_HOLD_PARTS);
}  // namespace

Limiter::Limiter(float threshold, float releaseMs)
    : threshold_(threshold),
      attackShare_(1.0f - onePoleKeepPerFrame(fx::limiter::LIMITER_ATTACK_MS)),
      releaseKeep_(std::pow(onePoleKeepPerFrame(releaseMs), static_cast<float>(LIMITER_UPDATE_FRAMES))),
      envelope_(threshold),
      framesToUpdate_(LIMITER_UPDATE_FRAMES) {}

FX_HOT void Limiter::holdPeaksFor(size_t frames) {
    updatesPerPart_ = std::max<size_t>(1, (frames + FRAMES_PER_PART_UPDATE - 1) / FRAMES_PER_PART_UPDATE);
}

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

// A sliding maximum in parts: the oldest part leaves when a new one begins.
FX_HOT void Limiter::hold(float peak) {
    if (++updatesInPart_ >= updatesPerPart_) {
        updatesInPart_ = 0;
        part_ = part_ + 1 < partPeaks_.size() ? part_ + 1 : 0;
        partPeaks_[part_] = 0.0f;
        heldPeak_ = 0.0f;
        for (float partPeak : partPeaks_) heldPeak_ = std::max(heldPeak_, partPeak);
    }
    partPeaks_[part_] = std::max(partPeaks_[part_], peak);
    heldPeak_ = std::max(heldPeak_, peak);
}

// The feedforward peak limiter's gain computer (Zoelzer, DAFX, ch. 4), once per LIMITER_UPDATE_FRAMES frames.
FX_HOT void Limiter::updateTargetGain() {
    hold(std::min(peak_, fx::limiter::LIMITER_LOUDEST_PEAK));
    envelope_ = std::max({heldPeak_, envelope_ * releaseKeep_, threshold_});
    targetGain_ = envelope_ > threshold_ ? threshold_ / envelope_ : 1.0f;
}
}  // namespace fx::dsp
