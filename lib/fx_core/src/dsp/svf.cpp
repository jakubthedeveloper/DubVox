#include "dsp/svf.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "dsp/flush_to_zero.h"
#include "fx_config.h"
#include "fx_hot.h"

namespace fx::dsp {
namespace {
constexpr float PI = 3.14159265358979f;
constexpr float SAMPLE_RATE_HZ = static_cast<float>(fx::audio::SAMPLE_RATE_HZ);
constexpr float HIGHEST_CORNER_HZ = fx::audio::HIGHEST_CORNER_PER_SAMPLE_RATE * SAMPLE_RATE_HZ;
// k = 1 / Q, Q = 1 / sqrt(2): the Butterworth damping.
constexpr float BUTTERWORTH_DAMPING = 1.41421356237f;
constexpr float BUTTERWORTH_Q = 0.70710678118f;
// The highest quality factor a caller can ask for: far past any resonance of the box, still stable.
constexpr float HIGHEST_Q = 10.0f;

// Not above 0 (also NaN) is 0 Hz: g = 0, the integrators hold their state.
FX_HOT float cornerKeptInRange(float hz) { return hz > 0.0f ? std::min(hz, HIGHEST_CORNER_HZ) : 0.0f; }

// Exactly 0 below the smallest normal float, otherwise x bit for bit (NaN fails the compare and passes): a state the
// pair flush keeps, because the other state holds a value, never stays a denormal.
FX_HOT float normalOrZero(float x) { return std::fabs(x) < std::numeric_limits<float>::min() ? 0.0f : x; }
}  // namespace

// The prewarped integrator gain g = tan(pi fc / fs) and the resolved zero-delay feedback loop (Zavalishin, The Art of
// VA Filter Design, ch. 4, the TPT SVF; Cytomic's SvfLinearTrapezoidal coefficients a1, a2, a3).
FX_HOT void Svf::setCornerHz(float hz) {
    const float g = std::tan(PI * cornerKeptInRange(hz) / SAMPLE_RATE_HZ);
    setCoefficients(g, BUTTERWORTH_DAMPING);
}

FX_HOT void Svf::setCornerHz(float hz, float q) {
    const float g = std::tan(PI * cornerKeptInRange(hz) / SAMPLE_RATE_HZ);
    setCoefficients(g, q > BUTTERWORTH_Q ? 1.0f / std::min(q, HIGHEST_Q) : BUTTERWORTH_DAMPING);
}

FX_HOT void Svf::setCoefficients(float g, float damping) {
    a1_ = 1.0f / (1.0f + g * (g + damping));
    a2_ = g * a1_;
    a3_ = g * a2_;
    damping_ = damping;
}

// Cytomic's SvfLinearTrapezoidal tick: the band-pass v1 and low-pass v2 from the two integrator states, which are
// then advanced (ic = 2 v - ic).
FX_HOT void Svf::process(float input) {
    const float v3 = input - ic2_;
    const float v1 = a1_ * ic1_ + a2_ * v3;
    const float v2 = ic2_ + a2_ * ic1_ + a3_ * v3;
    advanceStates(2.0f * v1 - ic1_, 2.0f * v2 - ic2_);
    lowpass_ = v2;
    highpass_ = input - damping_ * v1 - v2;
}

// The states are fed back, so they are flushed, as a pair: in a decay at a low corner ic1 is about g times ic2 (g is
// 0.0014 at 20 Hz), and flushing ic1 alone would cut the path that empties ic2, leaving ic2 to fall by 2 a3 per
// sample (4e-6 at 20 Hz: about 30 s from 2e-13 to exact 0). Together, the decay keeps its own rate down to the
// threshold; a NaN fails the compare and passes, as in flushToZero. While one state holds a value (a constant input
// holds ic2 at the input) the other can still decay on its own: below the normal range it is 0, so neither state ever
// stays a denormal (de Soras, "Denormal numbers in floating point signal processing applications", 2005).
FX_HOT void Svf::advanceStates(float ic1, float ic2) {
    const bool silent = flushToZero(std::fabs(ic1) + std::fabs(ic2)) == 0.0f;
    ic1_ = silent ? 0.0f : normalOrZero(ic1);
    ic2_ = silent ? 0.0f : normalOrZero(ic2);
}

FX_HOT float Svf::lowpass() const { return lowpass_; }

FX_HOT float Svf::highpass() const { return highpass_; }
}  // namespace fx::dsp
