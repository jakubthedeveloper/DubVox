#pragma once

namespace fx::dsp {
// Turns a loud signal down instead of bending its waveform: a peak limiter with a hard knee and no look-ahead. Up to
// the threshold the signal passes bit for bit. Above it a peak envelope (instant rise, slow release) sets the gain
// threshold / peak, and the gain glides there over a short attack, so a steady sound is held at the threshold with its
// waveform intact and comes back up slowly when it gets quieter. The start of a sudden loud sound passes above the
// threshold until the gain arrives (at most LIMITER_UPDATE_FRAMES frames plus the attack), so a clip that states a hard
// ceiling belongs after it. The gain is never above 1 and never below 0.
// Cost: a compare, a multiply-add and a multiply per frame, and one division every LIMITER_UPDATE_FRAMES frames while
// it limits.
class Limiter {
 public:
    // `threshold` above 0. The times are LIMITER_ATTACK_MS and LIMITER_RELEASE_MS.
    explicit Limiter(float threshold);
    // One sample. NaN passes and does not touch the gain; after an infinity the gain recovers in finite time.
    float process(float x);

 private:
    void observe(float x);
    void updateTargetGain();

    float threshold_;
    float attackShare_;
    float releaseKeep_;
    // The peak of the frames since the last update.
    float peak_ = 0.0f;
    // The released peak. Never decays below the threshold, so it never becomes a denormal.
    float envelope_;
    float targetGain_ = 1.0f;
    float gain_ = 1.0f;
    int framesToUpdate_;
};
}  // namespace fx::dsp
