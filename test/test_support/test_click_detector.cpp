#include <unity.h>

#include <cmath>
#include <algorithm>
#include <cstddef>
#include <limits>
#include <utility>

#include "click_detector.h"
#include "generators.h"

using fx::test::ClickReport;
using fx::test::PI;
using fx::test::SAMPLE_RATE_HZ_DOUBLE;
using fx::test::Signal;

namespace {
constexpr float LOW_HZ = 100.0f;
constexpr float AMPLITUDE = 0.5f;
// A clean sine at fMax has a ratio of exactly 1; float rounding of the samples adds a little.
constexpr float CLEAN_SINE_RATIO_LIMIT = 1.01f;
// A step lands on the frame before it and the one after; 2 frames covers both.
constexpr size_t CLICK_POSITION_TOLERANCE_FRAMES = 2;
// A NaN or Inf sample spoils the second differences of the frame before it, its own and the next.
constexpr size_t BAD_SAMPLE_POSITION_TOLERANCE_FRAMES = 1;
// A single-sample spike is reported at the frame before it or on it.
constexpr size_t SPIKE_POSITION_TOLERANCE_FRAMES = 1;

void assertClickNear(size_t expectedFrame, size_t toleranceFrames, const ClickReport& report) {
    TEST_ASSERT_TRUE(report.found);
    TEST_ASSERT_UINT_WITHIN(toleranceFrames, expectedFrame, report.firstFrame);
}

void testCleanSineHasNoClick() {
    const Signal signal = fx::test::sine(fx::test::framesFor(1.0f), LOW_HZ, AMPLITUDE);

    const ClickReport report = fx::test::detectClicks(signal, LOW_HZ);

    TEST_ASSERT_FALSE(report.found);
    TEST_ASSERT_TRUE(report.worstRatio <= CLEAN_SINE_RATIO_LIMIT);
}

void testSweepUpToTheExpectedFrequencyHasNoClick() {
    const float endHz = 400.0f;
    const Signal signal = fx::test::sweep(fx::test::framesFor(2.0f), 50.0f, endHz, AMPLITUDE);

    TEST_ASSERT_FALSE(fx::test::detectClicks(signal, endHz).found);
}

void testRaisedCosineFadesHaveNoClick() {
    const size_t frames = fx::test::framesFor(1.0f);
    const Signal signal = fx::test::sineBurst(frames, LOW_HZ, AMPLITUDE, fx::test::framesFor(0.1f),
                                              fx::test::framesFor(0.8f), fx::test::framesFor(0.05f));

    TEST_ASSERT_FALSE(fx::test::detectClicks(signal, LOW_HZ).found);
}

void testTailSetToExactZeroHasNoClick() {
    const double decaySeconds = 0.1;
    const double zeroBelow = 1e-6;
    Signal signal = fx::test::sine(fx::test::framesFor(3.0f), LOW_HZ, AMPLITUDE);
    for (size_t n = 0; n < signal.size(); ++n) {
        const double envelope = std::exp(-static_cast<double>(n) / SAMPLE_RATE_HZ_DOUBLE / decaySeconds);
        const double value = static_cast<double>(signal[n]) * envelope;
        signal[n] = static_cast<double>(AMPLITUDE) * envelope < zeroBelow ? 0.0f : static_cast<float>(value);
    }
    TEST_ASSERT_TRUE(signal.back() == 0.0f);

    TEST_ASSERT_FALSE(fx::test::detectClicks(signal, LOW_HZ).found);
}

// A 100 Hz, 0.5 sine with 0.01 added from JUMP_FRAME on.
constexpr size_t JUMP_FRAME = 22050;
Signal sineWithJump() {
    Signal signal = fx::test::sine(fx::test::framesFor(1.0f), LOW_HZ, AMPLITUDE);
    for (size_t n = JUMP_FRAME; n < signal.size(); ++n) signal[n] += 0.01f;
    return signal;
}

// A 100 Hz, 0.5 sine that goes on as a 50 Hz sine from its first rising zero crossing at or
// after frame 22050: value continuous, slope halved. Returns the signal and that crossing.
std::pair<Signal, size_t> sineWithKink() {
    Signal signal = fx::test::sine(fx::test::framesFor(1.0f), LOW_HZ, AMPLITUDE);
    size_t crossing = 22050;
    while (!(signal[crossing - 1] < 0.0f && signal[crossing] >= 0.0f)) ++crossing;
    const double halfHz = static_cast<double>(LOW_HZ) / 2.0;
    for (size_t n = crossing; n < signal.size(); ++n) {
        const double t = static_cast<double>(n - crossing) / SAMPLE_RATE_HZ_DOUBLE;
        signal[n] = static_cast<float>(static_cast<double>(AMPLITUDE) * std::sin(2.0 * PI * halfHz * t));
    }
    return {signal, crossing};
}

void testJumpIsAClick() {
    assertClickNear(JUMP_FRAME, CLICK_POSITION_TOLERANCE_FRAMES, fx::test::detectClicks(sineWithJump(), LOW_HZ));
}

void testKinkIsAClick() {
    const auto [signal, crossing] = sineWithKink();

    assertClickNear(crossing, CLICK_POSITION_TOLERANCE_FRAMES, fx::test::detectClicks(signal, LOW_HZ));
}

void testSingleSampleInSilenceIsAClick() {
    const size_t spikeFrame = 12345;
    const Signal signal = fx::test::impulse(fx::test::framesFor(1.0f), spikeFrame, 0.001f);

    assertClickNear(spikeFrame, SPIKE_POSITION_TOLERANCE_FRAMES, fx::test::detectClicks(signal, LOW_HZ));
}

// Loud for 0.5 s, a 50 ms raised-cosine ramp down to 0.01, quiet for 0.5 s with a step of 0.001
// 0.25 s after the ramp. Measured against the loud part the step would be below the limit.
void testClickLevelIsLocal() {
    const double loudAmplitude = 0.5;
    const double quietAmplitude = 0.01;
    const size_t rampStart = fx::test::framesFor(0.5f);
    const size_t rampFrames = fx::test::framesFor(0.05f);
    const size_t stepFrame = rampStart + rampFrames + fx::test::framesFor(0.25f);
    Signal signal = fx::test::sine(rampStart + rampFrames + fx::test::framesFor(0.5f), LOW_HZ, 1.0f);
    for (size_t n = 0; n < signal.size(); ++n) {
        const double ramp = n < rampStart ? 0.0 : std::min(1.0, static_cast<double>(n - rampStart) / rampFrames);
        const double envelope = quietAmplitude + (loudAmplitude - quietAmplitude) * (0.5 + 0.5 * std::cos(PI * ramp));
        signal[n] = static_cast<float>(envelope * static_cast<double>(signal[n]));
        if (n >= stepFrame) signal[n] += 0.001f;
    }

    assertClickNear(stepFrame, CLICK_POSITION_TOLERANCE_FRAMES, fx::test::detectClicks(signal, 2.0f * LOW_HZ));
}

void assertBadSampleIsAnInfiniteClick(float badValue) {
    const size_t badFrame = 1000;
    Signal signal = fx::test::sine(fx::test::framesFor(1.0f), LOW_HZ, AMPLITUDE);
    signal[badFrame] = badValue;

    const ClickReport report = fx::test::detectClicks(signal, LOW_HZ);

    assertClickNear(badFrame, BAD_SAMPLE_POSITION_TOLERANCE_FRAMES, report);
    TEST_ASSERT_FLOAT_IS_INF(report.worstRatio);
    TEST_ASSERT_TRUE(report.worstRatio > 0.0f);
}

void testNanSampleIsAClick() { assertBadSampleIsAnInfiniteClick(std::numeric_limits<float>::quiet_NaN()); }

void testInfSampleIsAClick() { assertBadSampleIsAnInfiniteClick(std::numeric_limits<float>::infinity()); }

// fMax by the rule for a plain 100 Hz tone (no pitch change).
constexpr float RULE_FMAX_HZ = fx::test::CLICK_FMAX_PER_TONE * LOW_HZ;

// A gain change from 0.5 to 1.0 through a one-pole smoother of 10 ms, starting at a crest.
void testSmoothedGainChangeIsNoClickAtTheRuleFmax() {
    const double smoothingSeconds = 0.010;
    const double coefficient = 1.0 - std::exp(-1.0 / (smoothingSeconds * SAMPLE_RATE_HZ_DOUBLE));
    const size_t crestFrame = fx::test::framesFor(25.25f / LOW_HZ);
    Signal signal = fx::test::sine(fx::test::framesFor(1.0f), LOW_HZ, AMPLITUDE);
    double gain = 0.5;
    for (size_t n = 0; n < signal.size(); ++n) {
        if (n >= crestFrame) gain += (1.0 - gain) * coefficient;
        signal[n] = static_cast<float>(gain * static_cast<double>(signal[n]));
    }

    TEST_ASSERT_FALSE(fx::test::detectClicks(signal, RULE_FMAX_HZ).found);
}

void testJumpIsAClickAtTheRuleFmax() {
    assertClickNear(JUMP_FRAME, CLICK_POSITION_TOLERANCE_FRAMES, fx::test::detectClicks(sineWithJump(), RULE_FMAX_HZ));
}

void testKinkIsAClickAtTheRuleFmax() {
    const auto [signal, crossing] = sineWithKink();

    assertClickNear(crossing, CLICK_POSITION_TOLERANCE_FRAMES, fx::test::detectClicks(signal, RULE_FMAX_HZ));
}

void testSignalShorterThanThreeFramesHasNoClick() {
    const ClickReport report = fx::test::detectClicks(Signal{0.0f, 1.0f}, LOW_HZ);

    TEST_ASSERT_FALSE(report.found);
    TEST_ASSERT_TRUE(report.worstRatio == 0.0f);
}
}  // namespace

void runClickDetectorTests() {
    RUN_TEST(testCleanSineHasNoClick);
    RUN_TEST(testSweepUpToTheExpectedFrequencyHasNoClick);
    RUN_TEST(testRaisedCosineFadesHaveNoClick);
    RUN_TEST(testTailSetToExactZeroHasNoClick);
    RUN_TEST(testJumpIsAClick);
    RUN_TEST(testKinkIsAClick);
    RUN_TEST(testSingleSampleInSilenceIsAClick);
    RUN_TEST(testClickLevelIsLocal);
    RUN_TEST(testNanSampleIsAClick);
    RUN_TEST(testInfSampleIsAClick);
    RUN_TEST(testSmoothedGainChangeIsNoClickAtTheRuleFmax);
    RUN_TEST(testJumpIsAClickAtTheRuleFmax);
    RUN_TEST(testKinkIsAClickAtTheRuleFmax);
    RUN_TEST(testSignalShorterThanThreeFramesHasNoClick);
}
