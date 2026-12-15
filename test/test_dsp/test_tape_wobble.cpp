#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "dsp/tape_wobble.h"
#include "failure_messages.h"
#include "fx_config.h"

using fx::dsp::TapeWobble;
using fx::test::failWithLimit;

namespace {
constexpr size_t FRAMES_PER_SECOND = fx::audio::SAMPLE_RATE_HZ;
constexpr double SAMPLE_RATE_HZ = fx::audio::SAMPLE_RATE_HZ;
constexpr size_t ALL_ZERO_SECONDS = 10;
constexpr size_t BOUND_SECONDS = 600;
constexpr size_t SAME_SEED_SECONDS = 10;
constexpr uint32_t OTHER_SEED = 0x12345678u;
// The spectrum over 60 s: a Hann window's main lobe is +-2 / 60 Hz wide, so its largest bin falls within 0.05 Hz of
// a sine. Every 64th frame is enough (a rate of 689 Hz, far above every part of the wobble but the drift's faint top).
constexpr size_t SPECTRUM_SECONDS = 60;
constexpr size_t SPECTRUM_DECIMATION = 64;
constexpr double SPECTRUM_STEP_HZ = 0.005;
constexpr double WOW_PEAK_TOLERANCE_HZ = 0.05;
// The drift alone over 10 minutes: about 1,800 independent stretches of its 1.5 Hz low-pass, so its measured standard
// deviation is within about 2 % of the true one; 10 % still sees a wrong noise gain (a missing square root is 50
// times).
constexpr size_t DRIFT_SECONDS = 600;
constexpr double DRIFT_SIGMAS_IN_DEPTH = 3.0;
constexpr double DRIFT_DEVIATION_TOLERANCE = 0.1;
// Two cycles differ by more than this share of the wow depth (the drift's random part).
constexpr double CYCLES_DIFFER_SHARE = 0.01;

// The configured wow, flutter and drift.
TapeWobble::Settings configured() {
    return {fx::delay::WOW_DEPTH,     fx::delay::WOW_RATE_HZ,        fx::delay::FLUTTER_DEPTH,
            fx::delay::FLUTTER_RATE_HZ, fx::delay::WOBBLE_DRIFT_DEPTH, fx::delay::WOBBLE_DRIFT_HZ};
}

// In float, as the settings add up.
double depthSum(const TapeWobble::Settings& settings) {
    return static_cast<double>(settings.wowDepth + settings.flutterDepth + settings.driftDepth);
}

std::vector<float> wobbleOf(const TapeWobble::Settings& settings, uint32_t seed, size_t frames) {
    TapeWobble wobble(settings, seed);
    std::vector<float> deviations(frames);
    for (float& deviation : deviations) deviation = wobble.next();
    return deviations;
}

void testWithEveryDepthZeroTheWobbleIsExactlyZero() {
    TapeWobble::Settings settings = configured();
    settings.wowDepth = 0.0f;
    settings.flutterDepth = 0.0f;
    settings.driftDepth = 0.0f;
    TapeWobble wobble(settings, fx::delay::TAPE_WOBBLE_SEED);
    for (size_t n = 0; n < ALL_ZERO_SECONDS * FRAMES_PER_SECOND; ++n)
        TEST_ASSERT_TRUE_MESSAGE(wobble.next() == 0.0f, "not exactly 0");
}

void testTheWobbleNeverGoesBeyondTheSumOfItsDepths() {
    const TapeWobble::Settings settings = configured();
    const double bound = depthSum(settings);
    TapeWobble wobble(settings, fx::delay::TAPE_WOBBLE_SEED);
    double largest = 0.0;
    for (size_t n = 0; n < BOUND_SECONDS * FRAMES_PER_SECOND; ++n) {
        const double deviation = std::fabs(static_cast<double>(wobble.next()));
        if (!(deviation <= bound)) failWithLimit("deviation beyond the depths", deviation, bound);
        largest = std::max(largest, deviation);
    }
    // A wobble that never moved would prove nothing.
    if (!(largest > static_cast<double>(settings.wowDepth))) failWithLimit("largest deviation", largest, bound);
}

void testTheSameSeedGivesTheSameWobble() {
    const size_t frames = SAME_SEED_SECONDS * FRAMES_PER_SECOND;
    TEST_ASSERT_TRUE_MESSAGE(wobbleOf(configured(), fx::delay::TAPE_WOBBLE_SEED, frames) ==
                                 wobbleOf(configured(), fx::delay::TAPE_WOBBLE_SEED, frames),
                             "one seed, two wobbles");
}

void testAnotherSeedGivesAnotherWobble() {
    const size_t frames = SAME_SEED_SECONDS * FRAMES_PER_SECOND;
    TEST_ASSERT_TRUE_MESSAGE(wobbleOf(configured(), fx::delay::TAPE_WOBBLE_SEED, frames) !=
                                 wobbleOf(configured(), OTHER_SEED, frames),
                             "another seed, the same wobble");
}

void testTheLargestPeakOfTheSpectrumIsTheWow() {
    const std::vector<float> deviations =
        wobbleOf(configured(), fx::delay::TAPE_WOBBLE_SEED, SPECTRUM_SECONDS * FRAMES_PER_SECOND);
    fx::test::Signal decimated;
    for (size_t n = 0; n < deviations.size(); n += SPECTRUM_DECIMATION) decimated.push_back(deviations[n]);
    const double decimatedRateHz = SAMPLE_RATE_HZ / static_cast<double>(SPECTRUM_DECIMATION);
    double peakHz = 0.0;
    double peak = -1.0;
    for (double hz = static_cast<double>(fx::delay::TAPE_WOBBLE_RATE_LOWEST_HZ);
         hz <= static_cast<double>(fx::delay::TAPE_WOBBLE_RATE_HIGHEST_HZ); hz += SPECTRUM_STEP_HZ) {
        const double amplitude =
            static_cast<double>(fx::test::amplitudeAt(decimated, static_cast<float>(hz), decimatedRateHz));
        if (amplitude > peak) {
            peak = amplitude;
            peakHz = hz;
        }
    }
    const double wowHz = static_cast<double>(fx::delay::WOW_RATE_HZ);
    if (std::fabs(peakHz - wowHz) > WOW_PEAK_TOLERANCE_HZ) failWithLimit("the largest peak is at Hz", peakHz, wowHz);
}

void testTheDriftHasAStandardDeviationOfAThirdOfItsDepth() {
    TapeWobble::Settings settings = configured();
    settings.wowDepth = 0.0f;
    settings.flutterDepth = 0.0f;
    TapeWobble wobble(settings, fx::delay::TAPE_WOBBLE_SEED);
    double sumOfSquares = 0.0;
    const size_t frames = DRIFT_SECONDS * FRAMES_PER_SECOND;
    for (size_t n = 0; n < frames; ++n) {
        const double deviation = static_cast<double>(wobble.next());
        sumOfSquares += deviation * deviation;
    }
    const double deviation = std::sqrt(sumOfSquares / static_cast<double>(frames));
    const double expected = static_cast<double>(settings.driftDepth) / DRIFT_SIGMAS_IN_DEPTH;
    if (std::fabs(deviation - expected) > DRIFT_DEVIATION_TOLERANCE * expected)
        failWithLimit("the drift's standard deviation", deviation, expected);
}

double peakOver(const std::vector<float>& deviations, size_t start, size_t frames) {
    double peak = -1.0;
    for (size_t n = start; n < start + frames; ++n) peak = std::max(peak, static_cast<double>(deviations[n]));
    return peak;
}

// Without flutter, so only the drift can make two wow cycles differ.
void testTwoConsecutiveCyclesOfWowDiffer() {
    TapeWobble::Settings settings = configured();
    settings.flutterDepth = 0.0f;
    const size_t period =
        static_cast<size_t>(std::lround(SAMPLE_RATE_HZ / static_cast<double>(fx::delay::WOW_RATE_HZ)));
    const std::vector<float> deviations = wobbleOf(settings, fx::delay::TAPE_WOBBLE_SEED, 2 * period);
    const double difference = std::fabs(peakOver(deviations, 0, period) - peakOver(deviations, period, period));
    const double least = CYCLES_DIFFER_SHARE * static_cast<double>(fx::delay::WOW_DEPTH);
    if (!(difference > least)) failWithLimit("the peaks of two wow cycles differ by", difference, least);
}
}  // namespace

void runTapeWobbleTests() {
    RUN_TEST(testWithEveryDepthZeroTheWobbleIsExactlyZero);
    RUN_TEST(testTheWobbleNeverGoesBeyondTheSumOfItsDepths);
    RUN_TEST(testTheSameSeedGivesTheSameWobble);
    RUN_TEST(testAnotherSeedGivesAnotherWobble);
    RUN_TEST(testTheLargestPeakOfTheSpectrumIsTheWow);
    RUN_TEST(testTheDriftHasAStandardDeviationOfAThirdOfItsDepth);
    RUN_TEST(testTwoConsecutiveCyclesOfWowDiffer);
}
