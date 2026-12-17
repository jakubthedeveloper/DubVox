#include <unity.h>

#include <cmath>
#include <cstddef>

#include "audio_signal.h"
#include "dsp/svf.h"
#include "fx_config.h"
#include "generators.h"
#include "tail_bounds.h"

namespace {
// Corners and decay times chosen so the bounds can be worked out by hand.
constexpr float SIXTH_OF_THE_SAMPLE_RATE_HZ = static_cast<float>(fx::audio::SAMPLE_RATE_HZ) / 6.0f;
constexpr double PLATE_DECAY_S = 1.9;
constexpr double FULL_SCALE = 1.0;
constexpr double HALF_THE_FLOOR = static_cast<double>(fx::audio::EXACT_ZERO_BELOW) / 2.0;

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
constexpr float QUARTER_OF_THE_SAMPLE_RATE_HZ = static_cast<float>(fx::audio::SAMPLE_RATE_HZ) / 4.0f;
constexpr double ROOT_TWO_LESS_ONE = 0.41421356237309515;
constexpr double POLE_RADIUS_TOLERANCE = 1e-12;
constexpr float NOISE_SECONDS = 0.5f;
constexpr unsigned NOISE_SEED = 5;

// g = tan(pi / 4) = 1, s = e^(j 3 pi / 4): |1 + s|^2 / |1 - s|^2 = (2 - sqrt 2) / (2 + sqrt 2) = (sqrt 2 - 1)^2.
void testTheSvfPoleRadiusAtAQuarterOfTheSampleRateIsRootTwoLessOne() {
    const double radius = fx::test::svfPoleRadius(QUARTER_OF_THE_SAMPLE_RATE_HZ);
    TEST_ASSERT_TRUE(std::fabs(radius - ROOT_TWO_LESS_ONE) <= POLE_RADIUS_TOLERANCE);
}

// From 8 (the state bound) by sqrt 2 - 1 per sample: ln(1e-15 / 8) / ln(0.414) = 41.5, so 42 samples, plus the one
// output after the states are flushed.
void testTheSvfAtAQuarterOfTheSampleRateTakesFortyThreeSamples() {
    TEST_ASSERT_EQUAL_size_t(43, fx::test::svfFramesToExactZero(QUARTER_OF_THE_SAMPLE_RATE_HZ, FULL_SCALE));
}

// The bound against the core's own Svf at the lowest TONE corner: after full-scale noise, the high-pass gives exact
// zeros from the bound on (without the margin).
void testTheSvfBoundCoversTheTailOfTheSvfAtTheLowestToneCorner() {
    const fx::test::Signal noise =
        fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), static_cast<float>(FULL_SCALE), NOISE_SEED);
    const size_t bound = fx::test::svfFramesToExactZero(fx::tone::TONE_AT_KNOB_MIN_HZ, FULL_SCALE);
    fx::dsp::Svf svf;
    svf.setCornerHz(fx::tone::TONE_AT_KNOB_MIN_HZ);
    for (float sample : noise) svf.process(sample);
    size_t lastNonZero = 0;
    for (size_t n = 1; n <= 2 * bound; ++n) {
        svf.process(0.0f);
        if (svf.highpass() != 0.0f) lastNonZero = n;
    }
    TEST_ASSERT_TRUE(lastNonZero > 0);
    TEST_ASSERT_TRUE(lastNonZero < bound);
}

// Worked out by hand for 40 Hz, 50 ms and 16 frames (the configured TONE_AT_KNOB_MIN_HZ, TONE_SMOOTHING_MS and
// TONE_COEFFICIENT_FRAMES; recompute them when those change): g = tan(pi 40 / 44100) = 0.0028495, a pole radius of
// 0.9959783, so from 8 (the state bound) ln(1.25e-16) / ln(0.9959783) = 9086.8, 9087 samples, plus the one output
// after the flush; 50 ms are 2205 frames; one coefficient step is 16.
constexpr float LOWEST_TONE_CORNER_HZ = 40.0f;
constexpr size_t SVF_FRAMES_AT_40_HZ = 9088;
constexpr size_t TONE_SMOOTHING_FRAMES = 2205;
constexpr size_t TONE_COEFFICIENT_STEP_FRAMES = 16;

void testTheSvfAtFortyHertzTakesNineThousandEightyEightSamples() {
    TEST_ASSERT_EQUAL_size_t(SVF_FRAMES_AT_40_HZ, fx::test::svfFramesToExactZero(LOWEST_TONE_CORNER_HZ, FULL_SCALE));
}

void testTheToneBoundIsTheSmoothingAndAStepThenTheSvfAtTheLowestCorner() {
    TEST_ASSERT_EQUAL_size_t(TONE_SMOOTHING_FRAMES + TONE_COEFFICIENT_STEP_FRAMES + SVF_FRAMES_AT_40_HZ,
                             fx::test::toneFramesToExactZero(FULL_SCALE));
}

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
    RUN_TEST(testTheSvfPoleRadiusAtAQuarterOfTheSampleRateIsRootTwoLessOne);
    RUN_TEST(testTheSvfAtAQuarterOfTheSampleRateTakesFortyThreeSamples);
    RUN_TEST(testTheSvfBoundCoversTheTailOfTheSvfAtTheLowestToneCorner);
    RUN_TEST(testTheSvfAtFortyHertzTakesNineThousandEightyEightSamples);
    RUN_TEST(testTheToneBoundIsTheSmoothingAndAStepThenTheSvfAtTheLowestCorner);
    RUN_TEST(testTheCombBoundIsWholePassesFromItsLinePeakPlusOneRound);
    RUN_TEST(testTheAllpassBoundIsWholePassesFromItsLinePeakPlusOneRound);
    RUN_TEST(testThePlateBoundIsTheSlowestCombThenTheAllpassesInSeries);
    RUN_TEST(testAnUnwobblingTapeSpansTheDelayPlusTheRoundingFrame);
    RUN_TEST(testATapeAQuarterSlowerSpansAThirdMoreFramesRoundedUpPlusTheRoundingFrame);
    RUN_TEST(testTheMarginIsHalfAsLongAgainRoundedUp);
}
