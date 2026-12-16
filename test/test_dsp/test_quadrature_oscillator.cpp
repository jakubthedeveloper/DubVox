#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "dsp/quadrature_oscillator.h"
#include "failure_messages.h"
#include "fx_config.h"

using fx::dsp::QuadratureOscillator;
using fx::test::failWithLimit;

namespace {
constexpr size_t FRAMES_PER_SECOND = fx::audio::SAMPLE_RATE_HZ;
constexpr float ONE_HZ = 1.0f;
constexpr size_t CROSSINGS_SECONDS = 10;
// "Within one frame": a crossing is counted on the first frame at or above 0.
constexpr size_t CROSSING_TOLERANCE_FRAMES = 1;
constexpr size_t ONE_HOUR_FRAMES = 3600 * FRAMES_PER_SECOND;
constexpr double AMPLITUDE_TOLERANCE = 0.001;
// Pulled back onto the circle, the radius stays within a few 1e-7 of 1, and the largest sample of a cycle is below the
// radius by at most 1 - cos(pi f / fs), 2.3e-6 at 30 Hz: 1e-5 holds with margin. Left alone, the point's rounding
// walks the radius away: measured over an hour, 1.4e-4 at 1 Hz and 2.8e-5 at the wow rate.
constexpr double PULLED_AMPLITUDE_TOLERANCE = 1e-5;
// The rates the delay accepts, in steps that cover the range: every one of them must stay finite.
constexpr size_t RATES_CHECKED = 64;
constexpr size_t FRAMES_PER_RATE = 10 * FRAMES_PER_SECOND;

void testAtOneHertzTheRisingZeroCrossingsAreOneSecondApart() {
    QuadratureOscillator oscillator;
    oscillator.setRateHz(ONE_HZ);
    std::vector<size_t> crossings;
    float previous = oscillator.next();
    for (size_t n = 1; n <= CROSSINGS_SECONDS * FRAMES_PER_SECOND + CROSSING_TOLERANCE_FRAMES; ++n) {
        const float value = oscillator.next();
        if (previous < 0.0f && value >= 0.0f) crossings.push_back(n);
        previous = value;
    }
    TEST_ASSERT_EQUAL_size_t(CROSSINGS_SECONDS, crossings.size());
    size_t before = 0;
    for (size_t crossing : crossings) {
        const size_t apart = crossing - before;
        const size_t off = apart > FRAMES_PER_SECOND ? apart - FRAMES_PER_SECOND : FRAMES_PER_SECOND - apart;
        if (off > CROSSING_TOLERANCE_FRAMES)
            failWithLimit("rising crossings apart in frames", static_cast<double>(apart), FRAMES_PER_SECOND);
        before = crossing;
    }
}

// The largest magnitude over the last whole cycle of an hour (one frame more, so the cycle's peak is in it).
double peakAfterAnHour(float hz) {
    QuadratureOscillator oscillator;
    oscillator.setRateHz(hz);
    const size_t cycle =
        static_cast<size_t>(std::ceil(static_cast<double>(FRAMES_PER_SECOND) / static_cast<double>(hz)));
    for (size_t n = 0; n < ONE_HOUR_FRAMES - cycle - 1; ++n) oscillator.next();
    double peak = 0.0;
    for (size_t n = 0; n <= cycle; ++n) peak = std::max(peak, std::fabs(static_cast<double>(oscillator.next())));
    return peak;
}

// The configured rates and both ends of the range the delay keeps any rate in.
void testAfterAnHourTheAmplitudeIsStillOne() {
    for (float hz : {fx::delay::TAPE_WOBBLE_RATE_LOWEST_HZ, fx::delay::WOW_RATE_HZ, fx::delay::FLUTTER_RATE_HZ,
                     fx::delay::TAPE_WOBBLE_RATE_HIGHEST_HZ}) {
        const double peak = peakAfterAnHour(hz);
        if (std::fabs(peak - 1.0) > AMPLITUDE_TOLERANCE) failWithLimit("peak after an hour", peak, 1.0);
    }
}

// The rates of the hour test and 1 Hz, where an oscillator that is never pulled back drifts the most.
void testPulledOntoTheCircleTheAmplitudeStaysWithinRoundingOfOneForAnHour() {
    for (float hz : {fx::delay::TAPE_WOBBLE_RATE_LOWEST_HZ, fx::delay::WOW_RATE_HZ, ONE_HZ, fx::delay::FLUTTER_RATE_HZ,
                     fx::delay::TAPE_WOBBLE_RATE_HIGHEST_HZ}) {
        const double peak = peakAfterAnHour(hz);
        if (std::fabs(peak - 1.0) > PULLED_AMPLITUDE_TOLERANCE) failWithLimit("peak after an hour", peak, 1.0);
    }
}

// Rates spread evenly on a log scale over the range the delay keeps any rate in, both ends included.
float checkedRate(size_t step) {
    const float lowest = fx::delay::TAPE_WOBBLE_RATE_LOWEST_HZ;
    const float highest = fx::delay::TAPE_WOBBLE_RATE_HIGHEST_HZ;
    return lowest * std::pow(highest / lowest, static_cast<float>(step) / static_cast<float>(RATES_CHECKED));
}

void testNoRateInTheAcceptedRangeGivesNanOrInfinity() {
    for (size_t step = 0; step <= RATES_CHECKED; ++step) {
        QuadratureOscillator oscillator;
        oscillator.setRateHz(checkedRate(step));
        for (size_t n = 0; n < FRAMES_PER_RATE; ++n) {
            if (!std::isfinite(oscillator.next()))
                failWithLimit("not finite at a rate of", static_cast<double>(checkedRate(step)), 0.0);
        }
    }
}

void testEveryRateInTheAcceptedRangeMoves() {
    for (size_t step = 0; step <= RATES_CHECKED; ++step) {
        QuadratureOscillator oscillator;
        oscillator.setRateHz(checkedRate(step));
        float peak = 0.0f;
        for (size_t n = 0; n < FRAMES_PER_RATE; ++n) peak = std::max(peak, std::fabs(oscillator.next()));
        if (!(peak > 0.0f)) failWithLimit("silent at a rate of", static_cast<double>(checkedRate(step)), 0.0);
    }
}
}  // namespace

void runQuadratureOscillatorTests() {
    RUN_TEST(testAtOneHertzTheRisingZeroCrossingsAreOneSecondApart);
    RUN_TEST(testAfterAnHourTheAmplitudeIsStillOne);
    RUN_TEST(testPulledOntoTheCircleTheAmplitudeStaysWithinRoundingOfOneForAnHour);
    RUN_TEST(testNoRateInTheAcceptedRangeGivesNanOrInfinity);
    RUN_TEST(testEveryRateInTheAcceptedRangeMoves);
}
