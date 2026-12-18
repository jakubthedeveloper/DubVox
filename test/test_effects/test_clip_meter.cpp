#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include "audio_signal.h"
#include "effects/clip_meter.h"
#include "fx_config.h"
#include "generators.h"

using fx::clip::CLIP_HOLD_FRAMES;
using fx::clip::CLIP_THRESHOLD;
using fx::test::Signal;

namespace {
// A peak just above the threshold, and a sine just under it: the shares are far above float rounding at 0.7 and far
// below anything a listener could tell.
constexpr float ABOVE_THRESHOLD = CLIP_THRESHOLD * 1.001f;
constexpr float JUST_UNDER_SHARE = 1e-4f;
constexpr float SINE_HZ = 220.0f;
constexpr float QUIET_SECONDS = 1.0f;
constexpr float LONG_SILENCE_SECONDS = 10.0f;
constexpr size_t BLOCK_OF_ONE_FRAME = 1;
constexpr size_t ODD_BLOCK_FRAMES = 17;
constexpr size_t MAIN_BLOCK_FRAMES = fx::audio::BLOCK_FRAMES;
// The second peak of the restart test, this long after the first.
constexpr float SECOND_PEAK_AFTER_MS = 100.0f;
// Float rounding of 10^(-3/20), stored as a float of about 0.7.
constexpr double THRESHOLD_ROUNDING = 1e-7;
constexpr double SIXTEEN_BIT_FULL_SCALE = 32768.0;
constexpr int FIRST_CODE_THAT_PASSES = 23198;

// Feeds `input` in blocks of `blockFrames`; the answer after each block.
std::vector<bool> litAfterEachBlock(fx::effects::ClipMeter& meter, const Signal& input, size_t blockFrames) {
    std::vector<bool> lit;
    for (size_t start = 0; start < input.size(); start += blockFrames) {
        meter.observe(input.data() + start, std::min(blockFrames, input.size() - start));
        lit.push_back(meter.isLit());
    }
    return lit;
}

bool litAtTheEndOf(const Signal& input) {
    fx::effects::ClipMeter meter;
    meter.observe(input.data(), input.size());
    return meter.isLit();
}

bool anyOn(const std::vector<bool>& lit) { return std::find(lit.begin(), lit.end(), true) != lit.end(); }

// The contract: a block whose last frame is L is lit when L - peak < CLIP_HOLD_FRAMES.
bool shouldBeLit(size_t lastFrameOfBlock, size_t peakFrame) {
    return lastFrameOfBlock >= peakFrame && lastFrameOfBlock - peakFrame < CLIP_HOLD_FRAMES;
}

void assertHeldFrom(size_t peakFrame, size_t blockFrames) {
    const size_t totalFrames = peakFrame + CLIP_HOLD_FRAMES + 3 * blockFrames;
    fx::effects::ClipMeter meter;
    const std::vector<bool> lit = litAfterEachBlock(meter, fx::test::impulse(totalFrames, peakFrame, ABOVE_THRESHOLD), blockFrames);
    for (size_t block = 0; block < lit.size(); ++block) {
        const size_t lastFrame = std::min((block + 1) * blockFrames, totalFrames) - 1;
        TEST_ASSERT_EQUAL_MESSAGE(shouldBeLit(lastFrame, peakFrame), lit[block], "lit state differs from the hold rule");
    }
}

void testANewMeterIsOff() {
    const fx::effects::ClipMeter meter;
    TEST_ASSERT_FALSE(meter.isLit());
}

void testSilenceKeepsItOff() {
    TEST_ASSERT_FALSE(litAtTheEndOf(fx::test::silence(fx::test::framesFor(QUIET_SECONDS))));
}

void testASineJustUnderTheThresholdKeepsItOff() {
    fx::effects::ClipMeter meter;
    const Signal sine = fx::test::sine(fx::test::framesFor(QUIET_SECONDS), SINE_HZ, CLIP_THRESHOLD * (1.0f - JUST_UNDER_SHARE));
    TEST_ASSERT_FALSE(anyOn(litAfterEachBlock(meter, sine, MAIN_BLOCK_FRAMES)));
}

void testASampleExactlyAtTheThresholdDoesNotLightIt() {
    TEST_ASSERT_FALSE(litAtTheEndOf(fx::test::impulse(MAIN_BLOCK_FRAMES, 5, CLIP_THRESHOLD)));
    TEST_ASSERT_FALSE(litAtTheEndOf(fx::test::impulse(MAIN_BLOCK_FRAMES, 5, -CLIP_THRESHOLD)));
}

void testASinglePeakAtAnyPositionOfABlockLightsItAtTheEndOfThatBlock() {
    for (float polarity : {1.0f, -1.0f}) {
        for (size_t frame : {size_t{0}, MAIN_BLOCK_FRAMES / 2, MAIN_BLOCK_FRAMES - 1}) {
            TEST_ASSERT_TRUE(litAtTheEndOf(fx::test::impulse(MAIN_BLOCK_FRAMES, frame, polarity * ABOVE_THRESHOLD)));
        }
    }
}

void testANanSampleDoesNotLightIt() {
    TEST_ASSERT_FALSE(litAtTheEndOf(fx::test::impulse(MAIN_BLOCK_FRAMES, 5, std::numeric_limits<float>::quiet_NaN())));
}

void testAnEmptyBlockLeavesALitIndicatorLit() {
    fx::effects::ClipMeter meter;
    const Signal peak = fx::test::impulse(MAIN_BLOCK_FRAMES, 0, ABOVE_THRESHOLD);
    meter.observe(peak.data(), peak.size());
    meter.observe(peak.data(), 0);
    TEST_ASSERT_TRUE(meter.isLit());
}

void testAnEmptyBlockLeavesANewMeterOff() {
    fx::effects::ClipMeter meter;
    const Signal peak = fx::test::impulse(MAIN_BLOCK_FRAMES, 0, ABOVE_THRESHOLD);
    meter.observe(peak.data(), 0);
    TEST_ASSERT_FALSE(meter.isLit());
}

void testAPeakIsHeldForTheHoldWhateverTheBlockSize() {
    for (size_t blockFrames : {MAIN_BLOCK_FRAMES, ODD_BLOCK_FRAMES}) {
        const size_t firstBlockStart = 3 * blockFrames;
        assertHeldFrom(firstBlockStart, blockFrames);
        assertHeldFrom(firstBlockStart + blockFrames - 1, blockFrames);
    }
}

bool litAtTheEndOfTheBlockHolding(size_t lastFrame, size_t peakFrame, size_t blockFrames) {
    fx::effects::ClipMeter meter;
    const Signal input = fx::test::impulse(lastFrame + 1, peakFrame, ABOVE_THRESHOLD);
    return litAfterEachBlock(meter, input, blockFrames).back();
}

// The last frame of a block exactly CLIP_HOLD_FRAMES - 1 after the peak is the last one lit, CLIP_HOLD_FRAMES the first off.
void testTheHoldEndsExactlyAtTheBoundaryWhateverTheBlockSize() {
    for (size_t blockFrames : {MAIN_BLOCK_FRAMES, ODD_BLOCK_FRAMES}) {
        const size_t blocksToTheBoundary = CLIP_HOLD_FRAMES / blockFrames + 1;
        const size_t lastFrame = (blocksToTheBoundary + 1) * blockFrames - 1;
        TEST_ASSERT_TRUE(litAtTheEndOfTheBlockHolding(lastFrame, lastFrame - (CLIP_HOLD_FRAMES - 1), blockFrames));
        TEST_ASSERT_FALSE(litAtTheEndOfTheBlockHolding(lastFrame, lastFrame - CLIP_HOLD_FRAMES, blockFrames));
    }
}

void testWithBlocksOfOneFrameAPeakKeepsItOnForExactlyTheHoldFrames() {
    const size_t peakFrame = 10;
    fx::effects::ClipMeter meter;
    const Signal input = fx::test::impulse(peakFrame + CLIP_HOLD_FRAMES + 10, peakFrame, ABOVE_THRESHOLD);
    const std::vector<bool> lit = litAfterEachBlock(meter, input, BLOCK_OF_ONE_FRAME);
    TEST_ASSERT_EQUAL_size_t(CLIP_HOLD_FRAMES, static_cast<size_t>(std::count(lit.begin(), lit.end(), true)));
    TEST_ASSERT_TRUE(lit[peakFrame]);
    TEST_ASSERT_TRUE(lit[peakFrame + CLIP_HOLD_FRAMES - 1]);
    TEST_ASSERT_FALSE(lit[peakFrame + CLIP_HOLD_FRAMES]);
}

void testANewPeakRestartsTheHold() {
    const size_t firstPeak = 100;
    const size_t secondPeak = firstPeak + fx::test::framesFor(SECOND_PEAK_AFTER_MS / 1000.0f);
    const size_t totalFrames = secondPeak + CLIP_HOLD_FRAMES + 3 * MAIN_BLOCK_FRAMES;
    Signal input = fx::test::impulse(totalFrames, firstPeak, ABOVE_THRESHOLD);
    input[secondPeak] = -ABOVE_THRESHOLD;
    fx::effects::ClipMeter meter;
    const std::vector<bool> lit = litAfterEachBlock(meter, input, MAIN_BLOCK_FRAMES);
    for (size_t block = 0; block < lit.size(); ++block) {
        const size_t lastFrame = (block + 1) * MAIN_BLOCK_FRAMES - 1;
        const bool expected = shouldBeLit(lastFrame, firstPeak) || shouldBeLit(lastFrame, secondPeak);
        TEST_ASSERT_EQUAL(expected, lit[block]);
    }
    TEST_ASSERT_TRUE_MESSAGE(lit[(firstPeak + CLIP_HOLD_FRAMES + MAIN_BLOCK_FRAMES) / MAIN_BLOCK_FRAMES],
                             "the first peak's hold must have been extended by the second");
}

void testTheThresholdIsMinus3DbfsInLinearFullScale() {
    const double expected = std::pow(10.0, static_cast<double>(fx::clip::CLIP_THRESHOLD_DBFS) / 20.0);
    TEST_ASSERT_TRUE_MESSAGE(std::fabs(expected - static_cast<double>(CLIP_THRESHOLD)) <= THRESHOLD_ROUNDING,
                             "CLIP_THRESHOLD is not 10^(CLIP_THRESHOLD_DBFS / 20)");
}

void testTheHoldIs150MsRoundedUpToWholeFrames() {
    const double frames = static_cast<double>(fx::clip::CLIP_HOLD_MS) / 1000.0 * fx::audio::SAMPLE_RATE_HZ;
    TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(std::ceil(frames - 1e-9)), CLIP_HOLD_FRAMES);
    TEST_ASSERT_EQUAL_UINT32(6615, CLIP_HOLD_FRAMES);
}

void testSixteenBitCode23198LightsItAndCode23197DoesNot() {
    const auto codeAsSample = [](int code) { return static_cast<float>(code / SIXTEEN_BIT_FULL_SCALE); };
    for (int sign : {1, -1}) {
        TEST_ASSERT_TRUE(litAtTheEndOf(fx::test::impulse(MAIN_BLOCK_FRAMES, 3, codeAsSample(sign * FIRST_CODE_THAT_PASSES))));
        TEST_ASSERT_FALSE(litAtTheEndOf(fx::test::impulse(MAIN_BLOCK_FRAMES, 3, codeAsSample(sign * (FIRST_CODE_THAT_PASSES - 1)))));
    }
}

std::vector<bool> litThroughALongSilenceAfterAPeak(fx::effects::ClipMeter& meter) {
    const Signal peak = fx::test::impulse(MAIN_BLOCK_FRAMES, 0, ABOVE_THRESHOLD);
    meter.observe(peak.data(), peak.size());
    return litAfterEachBlock(meter, fx::test::silence(fx::test::framesFor(LONG_SILENCE_SECONDS)), MAIN_BLOCK_FRAMES);
}

void testALongSilenceGoesOffAndStaysOff() {
    fx::effects::ClipMeter meter;
    const std::vector<bool> lit = litThroughALongSilenceAfterAPeak(meter);
    TEST_ASSERT_FALSE(lit.back());
    const auto firstOff = std::find(lit.begin(), lit.end(), false);
    TEST_ASSERT_FALSE_MESSAGE(std::find(firstOff, lit.end(), true) != lit.end(), "the indicator came on again in silence");
}

void testANewPeakAfterALongSilenceLightsItAgain() {
    fx::effects::ClipMeter meter;
    litThroughALongSilenceAfterAPeak(meter);
    const Signal peak = fx::test::impulse(MAIN_BLOCK_FRAMES, 0, ABOVE_THRESHOLD);
    meter.observe(peak.data(), peak.size());
    TEST_ASSERT_TRUE(meter.isLit());
}

// The count must saturate for a block of any length, so a silence after a block longer than the hold cannot start
// from a count above the hold. (A wrap would take 2^32 frames: not reachable here, the code shows it.)
void testABlockLongerThanTheHoldReadsOffAndTheMeterStillWorks() {
    const size_t longBlock = CLIP_HOLD_FRAMES + 100;
    fx::effects::ClipMeter meter;
    const Signal peakAtStart = fx::test::impulse(longBlock, 0, ABOVE_THRESHOLD);
    meter.observe(peakAtStart.data(), peakAtStart.size());
    TEST_ASSERT_FALSE(meter.isLit());

    const Signal silence = fx::test::silence(MAIN_BLOCK_FRAMES);
    meter.observe(silence.data(), silence.size());
    TEST_ASSERT_FALSE(meter.isLit());

    const Signal peakAtEnd = fx::test::impulse(MAIN_BLOCK_FRAMES, MAIN_BLOCK_FRAMES - 1, ABOVE_THRESHOLD);
    meter.observe(peakAtEnd.data(), peakAtEnd.size());
    TEST_ASSERT_TRUE(meter.isLit());
    const std::vector<bool> lit = litAfterEachBlock(meter, fx::test::silence(CLIP_HOLD_FRAMES + MAIN_BLOCK_FRAMES), 1);
    TEST_ASSERT_EQUAL_size_t(CLIP_HOLD_FRAMES - 1, static_cast<size_t>(std::count(lit.begin(), lit.end(), true)));
}
}  // namespace

void runClipMeterTests() {
    RUN_TEST(testANewMeterIsOff);
    RUN_TEST(testSilenceKeepsItOff);
    RUN_TEST(testASineJustUnderTheThresholdKeepsItOff);
    RUN_TEST(testASampleExactlyAtTheThresholdDoesNotLightIt);
    RUN_TEST(testASinglePeakAtAnyPositionOfABlockLightsItAtTheEndOfThatBlock);
    RUN_TEST(testANanSampleDoesNotLightIt);
    RUN_TEST(testAnEmptyBlockLeavesALitIndicatorLit);
    RUN_TEST(testAnEmptyBlockLeavesANewMeterOff);
    RUN_TEST(testAPeakIsHeldForTheHoldWhateverTheBlockSize);
    RUN_TEST(testTheHoldEndsExactlyAtTheBoundaryWhateverTheBlockSize);
    RUN_TEST(testABlockLongerThanTheHoldReadsOffAndTheMeterStillWorks);
    RUN_TEST(testWithBlocksOfOneFrameAPeakKeepsItOnForExactlyTheHoldFrames);
    RUN_TEST(testANewPeakRestartsTheHold);
    RUN_TEST(testTheThresholdIsMinus3DbfsInLinearFullScale);
    RUN_TEST(testTheHoldIs150MsRoundedUpToWholeFrames);
    RUN_TEST(testSixteenBitCode23198LightsItAndCode23197DoesNot);
    RUN_TEST(testALongSilenceGoesOffAndStaysOff);
    RUN_TEST(testANewPeakAfterALongSilenceLightsItAgain);
}
