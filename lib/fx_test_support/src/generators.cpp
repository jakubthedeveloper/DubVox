#include "generators.h"

#include <algorithm>
#include <cmath>

namespace fx::test {
namespace {
// Numerical Recipes 32-bit linear congruential generator: a full-period bijection of the
// state, so every seed (0 included) gives noise and different seeds give different noise.
constexpr uint32_t LCG_MULTIPLIER = 1664525u;
constexpr uint32_t LCG_INCREMENT = 1013904223u;
// The top 24 bits of the state are the well-mixed ones and fit a float mantissa exactly.
constexpr int NOISE_BITS = 24;
constexpr double NOISE_LEVELS = 1u << NOISE_BITS;

double secondsAt(size_t frame) { return static_cast<double>(frame) / SAMPLE_RATE_HZ_DOUBLE; }

// Hann-shaped fade-in gain of the `index`-th frame of a fade of `fadeFrames` frames.
double raisedCosineGain(size_t index, size_t fadeFrames) {
    return 0.5 - 0.5 * std::cos(PI * static_cast<double>(index) / static_cast<double>(fadeFrames));
}

double burstGain(size_t index, size_t burstFrames, size_t fadeFrames) {
    const size_t fromEnd = burstFrames - 1 - index;
    const size_t nearestEdge = std::min(index, fromEnd);
    return nearestEdge < fadeFrames ? raisedCosineGain(nearestEdge, fadeFrames) : 1.0;
}

// Exponential sweep phase, the integral of f0 * r^(t/T) (Farina, AES 108th Convention, 2000).
double sweepPhase(double t, double startHz, double endHz, double durationSeconds) {
    const double logRatio = std::log(endHz / startHz);
    if (durationSeconds <= 0.0 || logRatio == 0.0) return 2.0 * PI * startHz * t;
    const double rate = logRatio / durationSeconds;
    return 2.0 * PI * startHz * std::expm1(rate * t) / rate;
}
}  // namespace

Signal silence(size_t frames) { return Signal(frames, 0.0f); }

Signal impulse(size_t frames, size_t atFrame, float amplitude) {
    Signal signal = silence(frames);
    if (atFrame < frames) signal[atFrame] = amplitude;
    return signal;
}

Signal sine(size_t frames, float frequencyHz, float amplitude, float phaseRadians) {
    Signal signal(frames);
    const double omega = 2.0 * PI * static_cast<double>(frequencyHz);
    for (size_t n = 0; n < frames; ++n) {
        signal[n] = static_cast<float>(static_cast<double>(amplitude) *
                                       std::sin(omega * secondsAt(n) + static_cast<double>(phaseRadians)));
    }
    return signal;
}

Signal sineBurst(size_t frames, float frequencyHz, float amplitude, size_t burstStart,
                 size_t burstFrames, size_t fadeFrames) {
    Signal signal = silence(frames);
    if (burstStart >= frames) return signal;
    const size_t burstEnd = burstStart + std::min(burstFrames, frames - burstStart);
    const Signal tone = sine(burstEnd - burstStart, frequencyHz, amplitude);
    for (size_t n = burstStart; n < burstEnd; ++n) {
        const size_t index = n - burstStart;
        signal[n] = static_cast<float>(static_cast<double>(tone[index]) *
                                       burstGain(index, burstFrames, fadeFrames));
    }
    return signal;
}

Signal ramp(size_t frames, float start, float stepPerFrame) {
    Signal signal(frames);
    for (size_t n = 0; n < frames; ++n) {
        signal[n] = static_cast<float>(static_cast<double>(start) +
                                       static_cast<double>(stepPerFrame) * static_cast<double>(n));
    }
    return signal;
}

Signal whiteNoise(size_t frames, float amplitude, uint32_t seed) {
    Signal signal(frames);
    uint32_t state = seed;
    for (float& sample : signal) {
        state = state * LCG_MULTIPLIER + LCG_INCREMENT;
        const double level = static_cast<double>(state >> (32 - NOISE_BITS));
        // Centre each of the levels in [-1, 1] so the levels are symmetric around 0.
        const double uniform = (2.0 * level + 1.0) / NOISE_LEVELS - 1.0;
        sample = static_cast<float>(static_cast<double>(amplitude) * uniform);
    }
    return signal;
}

Signal sweep(size_t frames, float startHz, float endHz, float amplitude) {
    Signal signal(frames);
    // The last frame sits at t = T, so the sweep reaches endHz exactly there.
    const double durationSeconds = frames > 1 ? secondsAt(frames - 1) : 0.0;
    for (size_t n = 0; n < frames; ++n) {
        const double phase = sweepPhase(secondsAt(n), static_cast<double>(startHz),
                                        static_cast<double>(endHz), durationSeconds);
        signal[n] = static_cast<float>(static_cast<double>(amplitude) * std::sin(phase));
    }
    return signal;
}
}  // namespace fx::test
