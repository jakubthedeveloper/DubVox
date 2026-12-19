#include "device/bench_signal.h"

#include <cmath>

#include "device/bench_cases.h"
#include "fx_config.h"

namespace fx::device {
namespace {
// Same generator as fx::test::whiteNoise: a 32-bit LCG whose top bits are the level.
constexpr uint32_t LCG_MULTIPLIER = 1664525u;
constexpr uint32_t LCG_INCREMENT = 1013904223u;
constexpr int NOISE_BITS = 24;
constexpr float NOISE_AMPLITUDE = 1.0f;

// A stand-in for the host's vowel: the box's cost depends on the level and on clipping, not on the formants or the
// vibrato.
constexpr int VOWEL_HARMONICS = 5;
constexpr float TWO_PI = 6.28318530717958647692f;
constexpr size_t PEAK_SEARCH_POINTS = 16384;
// The search grid can miss the true peak by a rounding error; keep the tone just under its peak.
constexpr float PEAK_SAFETY = 0.999f;

float harmonicSum(float phase) {
    float sum = 0.0f;
    for (int harmonic = 1; harmonic <= VOWEL_HARMONICS; ++harmonic) {
        sum += std::sin(static_cast<float>(harmonic) * phase) / static_cast<float>(harmonic);
    }
    return sum;
}

float onePeriodPeak() {
    float peak = 0.0f;
    for (size_t i = 0; i < PEAK_SEARCH_POINTS; ++i) {
        const float phase = TWO_PI * static_cast<float>(i) / static_cast<float>(PEAK_SEARCH_POINTS);
        peak = std::fmax(peak, std::fabs(harmonicSum(phase)));
    }
    return peak;
}

// The normalising search is slow, so it runs once, not in every constructor. The static is a cached
// constant, not state: it never changes after the first call, which happens outside the timed part.
float vowelGain() {
    static const float gain = BENCH_VOWEL_PEAK * PEAK_SAFETY / onePeriodPeak();
    return gain;
}

float vowelPhaseStep() { return TWO_PI * BENCH_VOWEL_HZ / static_cast<float>(fx::audio::SAMPLE_RATE_HZ); }
}  // namespace

BenchSignal::BenchSignal(BenchInput input, uint32_t seed)
    : input_(input), noiseState_(seed), vowelGain_(input == BenchInput::Vowel ? vowelGain() : 0.0f) {}

void BenchSignal::fill(float* block, size_t frames) {
    for (size_t i = 0; i < frames; ++i) {
        switch (input_) {
            case BenchInput::Silence: block[i] = 0.0f; break;
            case BenchInput::Noise: block[i] = nextNoiseSample(); break;
            case BenchInput::Vowel: block[i] = nextVowelSample(); break;
        }
    }
}

float BenchSignal::nextNoiseSample() {
    noiseState_ = noiseState_ * LCG_MULTIPLIER + LCG_INCREMENT;
    const auto level = static_cast<int32_t>(noiseState_ >> (32 - NOISE_BITS));
    // 2 * level + 1 needs 25 bits, which a float cannot hold: subtract the offset in integers first.
    const float centred = static_cast<float>((2 * level + 1) - (int32_t{1} << NOISE_BITS));
    return NOISE_AMPLITUDE * (centred / static_cast<float>(int32_t{1} << NOISE_BITS));
}

float BenchSignal::nextVowelSample() {
    const float sample = vowelGain_ * harmonicSum(vowelPhase_);
    vowelPhase_ += vowelPhaseStep();
    if (vowelPhase_ >= TWO_PI) vowelPhase_ -= TWO_PI;
    return sample;
}
}  // namespace fx::device
