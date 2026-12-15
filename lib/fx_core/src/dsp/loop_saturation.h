#pragma once

namespace fx::dsp {
// Saturation curves for the delay loop (the tape's saturation), beside SoftClip's knee. Each is scaled to `ceiling`
// (above 0) and has what the loop needs: odd, exactly 0 at 0, slope at most 1 everywhere (so it never turns a decay
// into a sustain), |f(x)| <= |x| exactly in float, never above the ceiling in magnitude; NaN gives NaN and +-infinity
// gives +-ceiling. Pure functions: no state, no allocation.

// x - 4 / (27 c^2) x^3 up to |x| = 1.5 c, where it reaches c with slope 0, and c beyond. A soft third harmonic on every
// repeat, more as it gets louder.
float cubicSaturation(float x, float ceiling);

// A rational approximation of c tanh(x / c): u = x / c kept within +-3, c u (27 + u^2) / (27 + 9 u^2), which reaches c
// with slope 0 at |u| = 3. Close to tanh without a transcendental call.
float rationalTanhSaturation(float x, float ceiling);
}  // namespace fx::dsp
