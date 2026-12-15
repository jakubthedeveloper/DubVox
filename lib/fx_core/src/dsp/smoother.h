#pragma once

namespace fx::dsp {
// The share of the distance a one-pole keeps per frame so that it is within 1 % of a step after
// `msToWithinOnePercent` (above 0): exp(-ln(100) / (time fs / 1000)). For every smoothing and release time.
float onePoleKeepPerFrame(float msToWithinOnePercent);

// A one-pole smoother for a parameter (the plan's Smoother; the tape motor's glide share is one too): each
// sample the value moves a fixed share of the way to the target, so a step becomes an exponential glide that never
// overshoots. It starts unset: the first target is taken at once (a new box starts at its first panel), later ones
// glide. A target of 0 is reached exactly.
class Smoother {
 public:
    // Once, before the audio: the time to reach the target within 1 % (tau = time / ln(100)). Not above 0 (also NaN)
    // takes every target at once.
    void setTimeMs(float msToWithinOnePercent);
    // Value and target `value` at once (tests, and the tape motor restarting its glide share at 1).
    void reset(float value);
    // Once per block: the first call jumps to the target, later ones glide to it.
    void setTarget(float target);
    // One sample: the value after one step towards the target.
    float next();
    float value() const;

 private:
    // exp(-1 / (tau fs)): the share of the distance to the target left after one sample.
    float keep_ = 0.0f;
    float target_ = 0.0f;
    float value_ = 0.0f;
    bool isSet_ = false;
};
}  // namespace fx::dsp
