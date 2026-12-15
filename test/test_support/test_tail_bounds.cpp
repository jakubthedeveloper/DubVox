#include <unity.h>

#include <cmath>
#include <cstddef>

#include "fx_config.h"
#include "tail_bounds.h"

namespace {
// Corners and decay times chosen so the bounds can be worked out by hand.
constexpr float SIXTH_OF_THE_SAMPLE_RATE_HZ = static_cast<float>(fx::audio::SAMPLE_RATE_HZ) / 6.0f;
constexpr double PLATE_DECAY_S = 1.9;
constexpr double FULL_SCALE = 1.0;
constexpr double HALF_THE_FLOOR = static_cast<double>(fx::audio::EXACT_ZERO_BELOW) / 2.0;
constexpr double MS_PER_SECOND = 1000.0;
// A smoothing or release time is the time to within 1 %: what is left of a step after it.
constexpr double LEFT_AFTER_ONE_RELEASE_TIME = 0.01;

// Halving from 1: 0.5^49 = 1.8e-15 is not yet below 1e-15, 0.5^50 = 8.9e-16 is: 50 passes of 10 frames.
void testHalvingFromOneTakesFiftyPasses() { TEST_ASSERT_EQUAL_size_t(500, fx::test::framesToFallBelow(1.0, 0.5, 10)); }

// A tenth per pass from 3: 3e-15 after 15 passes, 3e-16 after 16: 16 passes of 7 frames.
void testATenthPerPassFromThreeTakesSixteenPasses() {
    TEST_ASSERT_EQUAL_size_t(112, fx::test::framesToFallBelow(3.0, 0.1, 7));
}

void testAPeakBelowTheFloorTakesNoFrames() {
    TEST_ASSERT_EQUAL_size_t(0, fx::test::framesToFallBelow(HALF_THE_FLOOR, 0.5, 10));
}

// g = tan(pi / 6) = 0.577, a fall of (1 - g) / (1 + g) = 2 - sqrt(3) = 0.268 per sample: 1e-15 is passed after
// ln(1e15) / ln(1 / 0.268) = 26.2, so 27 samples, plus the one output after the state is flushed.
void testTheOnePoleAtASixthOfTheSampleRateTakesTwentyEightSamples() {
    TEST_ASSERT_EQUAL_size_t(28, fx::test::onePoleFramesToExactZero(SIXTH_OF_THE_SAMPLE_RATE_HZ, FULL_SCALE));
}

// Line peak 0.1 / (1 - 0.9) = 1; ln(1e15) / ln(1 / 0.9) = 327.8, so 328 passes of 100, plus one round of 101.
void testTheCombBoundIsWholePassesFromItsLinePeakPlusOneRound() {
    TEST_ASSERT_EQUAL_size_t(32901, fx::test::combFramesToExactZero(100, 0.9, 0.1));
}

// Line peak (1 + 0.5) 1 = 1.5; log2(1.5e15) = 50.4, so 51 passes of 100, plus one round of 101.
void testTheAllpassBoundIsWholePassesFromItsLinePeakPlusOneRound() {
    TEST_ASSERT_EQUAL_size_t(5201, fx::test::allpassFramesToExactZero(100, 0.5, FULL_SCALE));
}

// At 1.9 s and peak 1 the 1116-frame comb is the slowest (g = 0.9121, line peak 11.38, 402 passes: 449 749 frames);
// the first allpass gets at most the combs' average line peak 10.39 (54 passes of 556: 30 581), the second twice
// that (55 passes of 441: 24 697). 505 027 frames, 11.5 s.
void testThePlateBoundIsTheSlowestCombThenTheAllpassesInSeries() {
    TEST_ASSERT_EQUAL_size_t(505027, fx::test::plateFramesToExactZero(PLATE_DECAY_S, FULL_SCALE));
}

// A tape at full speed spans the delay itself, plus the frame for the rounding of the offset and the positions.
void testAnUnwobblingTapeSpansTheDelayPlusTheRoundingFrame() {
    TEST_ASSERT_EQUAL_size_t(101, fx::test::wobblingDelayFrames(100, 0.0));
}

// A quarter slower: 100 / 0.75 = 133.3 frames, rounded up to 134, plus the rounding frame.
void testATapeAQuarterSlowerSpansAThirdMoreFramesRoundedUpPlusTheRoundingFrame() {
    TEST_ASSERT_EQUAL_size_t(135, fx::test::wobblingDelayFrames(100, 0.25));
}

// The gate's envelope as a one-pole with zero input, step by step in double: it keeps 0.01^(1 / release frames) a
// frame (what is left after one release time is 1 %), counted until it is below EXACT_ZERO_BELOW, plus the one frame
// of hiss after it. From full scale that is 7.5 release times (16 537.5 frames), so 16 538 frames, plus one.
void testTheGateReleaseIsTheFramesAOnePoleTakesToFallBelowTheFloorPlusOne() {
    const double releaseFrames =
        static_cast<double>(fx::delay::HISS_GATE_RELEASE_MS) * static_cast<double>(fx::audio::SAMPLE_RATE_HZ) /
        MS_PER_SECOND;
    const double keep = std::pow(LEFT_AFTER_ONE_RELEASE_TIME, 1.0 / releaseFrames);
    size_t frames = 0;
    for (double envelope = FULL_SCALE; envelope >= static_cast<double>(fx::audio::EXACT_ZERO_BELOW); envelope *= keep)
        ++frames;
    TEST_ASSERT_EQUAL_size_t(frames + 1, fx::test::gateReleaseFrames(FULL_SCALE));
}

void testTheMarginIsHalfAsLongAgainRoundedUp() {
    TEST_ASSERT_EQUAL_size_t(1500, fx::test::withTailMargin(1000));
    TEST_ASSERT_EQUAL_size_t(1502, fx::test::withTailMargin(1001));
}
}  // namespace

void runTailBoundsTests() {
    RUN_TEST(testHalvingFromOneTakesFiftyPasses);
    RUN_TEST(testATenthPerPassFromThreeTakesSixteenPasses);
    RUN_TEST(testAPeakBelowTheFloorTakesNoFrames);
    RUN_TEST(testTheOnePoleAtASixthOfTheSampleRateTakesTwentyEightSamples);
    RUN_TEST(testTheCombBoundIsWholePassesFromItsLinePeakPlusOneRound);
    RUN_TEST(testTheAllpassBoundIsWholePassesFromItsLinePeakPlusOneRound);
    RUN_TEST(testThePlateBoundIsTheSlowestCombThenTheAllpassesInSeries);
    RUN_TEST(testAnUnwobblingTapeSpansTheDelayPlusTheRoundingFrame);
    RUN_TEST(testATapeAQuarterSlowerSpansAThirdMoreFramesRoundedUpPlusTheRoundingFrame);
    RUN_TEST(testTheGateReleaseIsTheFramesAOnePoleTakesToFallBelowTheFloorPlusOne);
    RUN_TEST(testTheMarginIsHalfAsLongAgainRoundedUp);
}
