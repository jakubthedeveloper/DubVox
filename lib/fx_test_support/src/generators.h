#pragma once
#include <cstddef>
#include <cstdint>

#include "audio_signal.h"

namespace fx::test {
Signal silence(size_t frames);

// One sample of `amplitude` at `atFrame`, exact zeros elsewhere.
Signal impulse(size_t frames, size_t atFrame, float amplitude = 1.0f);

// amplitude * sin(2 pi f n / fs + phase), the phase computed from n so long signals do not drift.
Signal sine(size_t frames, float frequencyHz, float amplitude, float phaseRadians = 0.0f);

// Zeros, then a sine starting at phase 0 on `burstStart` for `burstFrames` frames, then zeros.
// Raised-cosine fades of `fadeFrames` at both ends of the burst; 0 means hard edges.
// A burst running past the end is cut off there and keeps the fade-out timing of the full burst.
Signal sineBurst(size_t frames, float frequencyHz, float amplitude, size_t burstStart,
                 size_t burstFrames, size_t fadeFrames);

// A straight line: start + stepPerFrame * n, computed in double and rounded once to float.
Signal ramp(size_t frames, float start, float stepPerFrame);

// Uniform noise in [-amplitude, amplitude], identical for the same seed on every machine.
Signal whiteNoise(size_t frames, float amplitude, uint32_t seed);

// A sine whose frequency moves exponentially from `startHz` at the first frame to `endHz`
// at the last, with a continuous phase starting at 0. Both frequencies must be above 0.
Signal sweep(size_t frames, float startHz, float endHz, float amplitude);
}  // namespace fx::test
