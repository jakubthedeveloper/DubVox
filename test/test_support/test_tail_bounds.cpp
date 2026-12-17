#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

#include "audio_signal.h"
#include "dsp/delay_line.h"
#include "dsp/svf.h"
#include "effects/plate_reverb.h"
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

// Line peak (1 + 0.5) 1 = 1.5; log2(1.5e15) = 50.4, so 51 passes of 100, plus one round of 101.
void testTheAllpassBoundIsWholePassesFromItsLinePeakPlusOneRound() {
    TEST_ASSERT_EQUAL_size_t(5201, fx::test::allpassFramesToExactZero(100, 0.5, FULL_SCALE));
}

// ---- The plate. The expected bounds are computed here from fx::plate with the worked formulas, so tuning the plate by
// ear does not break the tests; the hand arithmetic in the comments is for the configuration of T15a, at peak 1.

// The one-pole high-pass's output is at most twice its input peak; the bandwidth low-pass gives one output more after
// its state is flushed.
constexpr double HIGHPASS_PEAK_GAIN = 2.0;
constexpr size_t OUTPUT_AFTER_FLUSH_FRAMES = 1;
// A decay time is a fall of 3 decades of amplitude, and the tank passes the decay gain twice per cycle.
constexpr double DECAY_DECADES_PER_PASS = -1.5;
constexpr double PASSES_PER_CYCLE = 2.0;
constexpr double PEAK_RELATIVE_TOLERANCE = 1e-12;
constexpr double SHORT_PLATE_DECAY_S = 0.2;

double diffuserGain(size_t diffuser) { return static_cast<double>(fx::plate::PLATE_INPUT_DIFFUSER_GAINS[diffuser]); }

// Twice the input peak after the high-pass, then (1 + 2 g) per diffuser: 2 x 2.5 x 2.5 x 2.25 x 2.25 = 63.28.
double expectedDiffusedPeak(double inputPeak) {
    double peak = HIGHPASS_PEAK_GAIN * inputPeak;
    for (size_t i = 0; i < fx::plate::PLATE_INPUT_DIFFUSER_GAINS.size(); ++i) peak *= 1.0 + 2.0 * diffuserGain(i);
    return peak;
}

// 132 595 frames: the 40 Hz high-pass 6062 (a fall of 0.994317 per sample, 6061 samples, and one), the bandwidth
// low-pass from 2 by 0.0005 per sample 6 (5 and one), the diffusers 26 461 (line peak 1.75 x 2, 125 passes of 210, and
// a round of 211), 20 512 (from 5), 45 523 and 34 031.
size_t expectedInputFrames(double inputPeak) {
    const double highpassPeak = HIGHPASS_PEAK_GAIN * inputPeak;
    const double bandwidthLoss = 1.0 - static_cast<double>(fx::plate::PLATE_BANDWIDTH);
    size_t frames = fx::test::onePoleFramesToExactZero(fx::plate::PLATE_INPUT_HIGHPASS_HZ, inputPeak) +
                    fx::test::framesToFallBelow(highpassPeak, bandwidthLoss, 1) + OUTPUT_AFTER_FLUSH_FRAMES;
    double peak = highpassPeak;
    for (size_t i = 0; i < fx::plate::PLATE_INPUT_DIFFUSER_FRAMES.size(); ++i) {
        frames += fx::test::allpassFramesToExactZero(fx::plate::PLATE_INPUT_DIFFUSER_FRAMES[i], diffuserGain(i), peak);
        peak *= 1.0 + 2.0 * diffuserGain(i);
    }
    return frames;
}

// The tank's parts at a decay time, from fx::plate.
struct Tank {
    double decay;
    double diffusion1;
    double diffusion2;
    double longestCycleFrames;
    double slowestRingLogPerFrame;
    size_t linesRoundFrames;
};

double longestGroupDelay(size_t frames, double gain) {
    return static_cast<double>(frames) * (1.0 + gain) / (1.0 - gain);
}

Tank tankAt(double decaySeconds) {
    Tank tank{};
    const double cycle = static_cast<double>(fx::effects::PlateReverb::tankCycleFrames());
    tank.decay =
        std::pow(10.0, DECAY_DECADES_PER_PASS * cycle / (fx::test::SAMPLE_RATE_HZ_DOUBLE * decaySeconds));
    tank.diffusion1 = static_cast<double>(fx::plate::PLATE_DECAY_DIFFUSION_1);
    tank.diffusion2 = std::clamp(tank.decay + static_cast<double>(fx::plate::PLATE_DECAY_DIFFUSION_2_ABOVE_DECAY),
                                 static_cast<double>(fx::plate::PLATE_DECAY_DIFFUSION_2_MIN),
                                 static_cast<double>(fx::plate::PLATE_DECAY_DIFFUSION_2_MAX));
    tank.slowestRingLogPerFrame = -std::numeric_limits<double>::infinity();
    for (size_t branch = 0; branch < fx::plate::PLATE_BRANCHES; ++branch) {
        const size_t modulated =
            fx::plate::PLATE_MODULATED_ALLPASS_FRAMES[branch] + fx::plate::PLATE_MODULATION_EXCURSION_FRAMES;
        const size_t allpass = fx::plate::PLATE_TANK_ALLPASS_FRAMES[branch];
        const size_t firstDelay = fx::plate::PLATE_FIRST_DELAY_FRAMES[branch];
        const size_t secondDelay = fx::plate::PLATE_SECOND_DELAY_FRAMES[branch];
        tank.longestCycleFrames += static_cast<double>(firstDelay + secondDelay) +
                                   longestGroupDelay(modulated, tank.diffusion1) +
                                   longestGroupDelay(allpass, tank.diffusion2);
        tank.slowestRingLogPerFrame =
            std::max({tank.slowestRingLogPerFrame, std::log(tank.diffusion1) / static_cast<double>(modulated),
                      std::log(tank.diffusion2) / static_cast<double>(allpass)});
        tank.linesRoundFrames += fx::dsp::DelayLine::framesToHold(modulated) +
                                 fx::dsp::DelayLine::framesToHold(firstDelay) +
                                 fx::dsp::DelayLine::framesToHold(allpass) +
                                 fx::dsp::DelayLine::framesToHold(secondDelay);
    }
    return tank;
}

double cycleLogPerFrame(const Tank& tank) {
    return PASSES_PER_CYCLE * std::log(tank.decay) / (fx::test::PLATE_CYCLE_SAFETY_FACTOR * tank.longestCycleFrames);
}

// From the content bound, at the slower of the cycle's fall and the allpass rings, then a round of every line.
size_t expectedTankFrames(const Tank& tank, double diffusedPeak) {
    const double contentPeak =
        diffusedPeak * (1.0 + 2.0 * tank.diffusion1) * (1.0 + 2.0 * tank.diffusion2) / (1.0 - tank.decay);
    const double logPerFrame = std::max(cycleLogPerFrame(tank), tank.slowestRingLogPerFrame);
    return fx::test::framesToFallBelow(contentPeak, std::exp(logPerFrame), 1) + tank.linesRoundFrames;
}

void testThePlateBoundIsItsInputStagesThenItsTank() {
    TEST_ASSERT_EQUAL_size_t(fx::test::plateInputFramesToExactZero(FULL_SCALE) +
                                 fx::test::plateTankFramesToExactZero(PLATE_DECAY_S,
                                                                      fx::test::plateDiffusedPeakBound(FULL_SCALE)),
                             fx::test::plateFramesToExactZero(PLATE_DECAY_S, FULL_SCALE));
}

void testThePlateInputStagesAreTheHighpassTheBandwidthAndEachDiffuserInSeries() {
    TEST_ASSERT_EQUAL_size_t(expectedInputFrames(FULL_SCALE), fx::test::plateInputFramesToExactZero(FULL_SCALE));
}

void testThePlateDiffusedPeakIsTheHighpassPeakThroughEveryDiffuserBound() {
    const double expected = expectedDiffusedPeak(FULL_SCALE);
    TEST_ASSERT_TRUE(std::fabs(fx::test::plateDiffusedPeakBound(FULL_SCALE) - expected) <=
                     PEAK_RELATIVE_TOLERANCE * expected);
}

// At 1.9 s the decay gain is 10^(-1.5 x 31990 / (44100 x 1.9)) = 0.267497 and decay diffusion 2 is 0.4175. The longest
// cycle is 23 046 frames of delays, 1020 and 1369 x 1.7 / 0.3 (the modulated allpasses) and 2667 and 3936 x 1.4175 /
// 0.5825: 52 651.8 frames, 55 284.4 with the safety factor, so the tank falls by ln(0.267497^2) / 55 284.4 =
// -4.7704e-5 per frame, slower than any allpass ring. From 63.28 x 2.4 x 1.835 / 0.732503 = 380.46:
// ln(380.46e15) / 4.7704e-5 = 848 566 frames, then a round of every line, 1021 + 6599 + 2668 + 5513 + 1370 + 6250 +
// 3937 + 4688 = 32 046.
void testAtTheLongestSpaceTheTankFallsByTheDecayGainSquaredPerLongestCycle() {
    const Tank tank = tankAt(PLATE_DECAY_S);
    TEST_ASSERT_TRUE_MESSAGE(cycleLogPerFrame(tank) > tank.slowestRingLogPerFrame, "an allpass ring is slower");
    TEST_ASSERT_EQUAL_size_t(expectedTankFrames(tank, FULL_SCALE),
                             fx::test::plateTankFramesToExactZero(PLATE_DECAY_S, FULL_SCALE));
}

// At 0.2 s the decay gain is 3.6e-6 (a fall of -5.0e-4 per frame over the cycle with the safety factor), and decay
// diffusion 2 its floor, 0.25: the right modulated allpass's own ring, 0.7 per 1369 frames (-2.605e-4 per frame), is
// the slowest. From 63.28 x 2.4 x 1.5 = 227.81: ln(227.81e15) / 2.605e-4 = 153 404 frames, then the round of 32 046.
void testAtAShortDecayTheTankFollowsTheSlowestAllpassRing() {
    const Tank tank = tankAt(SHORT_PLATE_DECAY_S);
    TEST_ASSERT_TRUE_MESSAGE(tank.slowestRingLogPerFrame > cycleLogPerFrame(tank), "the cycle is slower");
    TEST_ASSERT_EQUAL_size_t(expectedTankFrames(tank, FULL_SCALE),
                             fx::test::plateTankFramesToExactZero(SHORT_PLATE_DECAY_S, FULL_SCALE));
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
    RUN_TEST(testTheAllpassBoundIsWholePassesFromItsLinePeakPlusOneRound);
    RUN_TEST(testThePlateBoundIsItsInputStagesThenItsTank);
    RUN_TEST(testThePlateInputStagesAreTheHighpassTheBandwidthAndEachDiffuserInSeries);
    RUN_TEST(testThePlateDiffusedPeakIsTheHighpassPeakThroughEveryDiffuserBound);
    RUN_TEST(testAtTheLongestSpaceTheTankFallsByTheDecayGainSquaredPerLongestCycle);
    RUN_TEST(testAtAShortDecayTheTankFollowsTheSlowestAllpassRing);
    RUN_TEST(testAnUnwobblingTapeSpansTheDelayPlusTheRoundingFrame);
    RUN_TEST(testATapeAQuarterSlowerSpansAThirdMoreFramesRoundedUpPlusTheRoundingFrame);
    RUN_TEST(testTheMarginIsHalfAsLongAgainRoundedUp);
}
