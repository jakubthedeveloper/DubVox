#include "dsp/one_pole_lowpass.h"

#include <algorithm>
#include <cmath>

#include "dsp/flush_to_zero.h"
#include "fx_config.h"
#include "fx_hot.h"

namespace fx::dsp {
namespace {
constexpr float PI = 3.14159265358979f;
constexpr float SAMPLE_RATE_HZ = static_cast<float>(fx::audio::SAMPLE_RATE_HZ);
constexpr float HIGHEST_CORNER_HZ = fx::audio::HIGHEST_CORNER_PER_SAMPLE_RATE * SAMPLE_RATE_HZ;

// Not above 0 (also NaN) is 0 Hz: the filter holds its state.
float cornerKeptInRange(float hz) { return hz > 0.0f ? std::min(hz, HIGHEST_CORNER_HZ) : 0.0f; }
}  // namespace

// Prewarped integrator gain g = tan(pi fc / fs), used as G = g / (1 + g) (Zavalishin, The Art of VA Filter
// Design, ch. 3, the TPT one-pole).
void OnePoleLowpass::setCornerHz(float hz) {
    const float g = std::tan(PI * cornerKeptInRange(hz) / SAMPLE_RATE_HZ);
    gain_ = g / (1.0f + g);
}

// v = (x - s) G, lp = v + s, s = lp + v (Zavalishin, ch. 3): a trapezoidal integrator, stable as the corner moves.
// The state is fed back, so it is flushed: a silent tail ends in exact zeros.
FX_HOT float OnePoleLowpass::process(float input) {
    const float v = (input - state_) * gain_;
    const float lowpass = v + state_;
    state_ = flushToZero(lowpass + v);
    return lowpass;
}
}  // namespace fx::dsp
