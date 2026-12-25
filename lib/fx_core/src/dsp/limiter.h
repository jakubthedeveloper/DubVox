#pragma once

#include <array>
#include <cstddef>

#include "fx_config.h"

namespace fx::dsp {
// Turns a loud signal down instead of bending its waveform: a peak limiter with a hard knee and no look-ahead. Up to
// the threshold the signal passes bit for bit. Above it a peak envelope (instant rise, an optional hold, a release)
// sets the gain threshold / peak, and the gain glides there over LIMITER_ATTACK_MS, so a steady sound is held at the
// threshold with its waveform intact and comes back up when it gets quieter. The start of a sudden loud sound passes
// above the threshold until the gain arrives (at most LIMITER_UPDATE_FRAMES frames plus the attack), so a clip that
// states a hard ceiling belongs after it. The gain is never above 1 and never below 0.
// Cost: a compare, a multiply-add and a multiply per frame; every LIMITER_UPDATE_FRAMES frames one division while it
// limits, and a look at LIMITER_HOLD_PARTS + 1 peaks at the end of each part of the hold.
class Limiter {
 public:
    // `threshold` above 0. `releaseMs` is the time for the envelope to fall to 1 % once the hold is over.
    Limiter(float threshold, float releaseMs);
    // The envelope does not fall below the loudest peak of the last `frames` frames, up to a part (one of
    // LIMITER_HOLD_PARTS) longer. A new limiter holds nothing.
    void holdPeaksFor(size_t frames);
    // One sample. NaN passes and does not touch the gain; after an infinity the gain recovers in finite time.
    float process(float x);

 private:
    void observe(float x);
    void hold(float peak);
    void updateTargetGain();

    float threshold_;
    float attackShare_;
    float releaseKeep_;
    // The peak of the frames since the last update.
    float peak_ = 0.0f;
    // The loudest peak of each part of the hold, the one being filled included, and the loudest of them all.
    std::array<float, fx::limiter::LIMITER_HOLD_PARTS + 1> partPeaks_{};
    float heldPeak_ = 0.0f;
    size_t part_ = 0;
    size_t updatesPerPart_ = 1;
    size_t updatesInPart_ = 0;
    // The held and released peak. Never decays below the threshold, so it never becomes a denormal.
    float envelope_;
    float targetGain_ = 1.0f;
    float gain_ = 1.0f;
    int framesToUpdate_;
};
}  // namespace fx::dsp
