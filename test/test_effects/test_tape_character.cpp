#include <unity.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include "audio_signal.h"
#include "effects/fx_memory.h"
#include "effects/tape_character.h"
#include "effects/tape_delay.h"
#include "failure_messages.h"
#include "fx_config.h"
#include "generators.h"

using fx::effects::DelayInterpolation;
using fx::effects::LoopSaturation;
using fx::effects::TapeCharacter;
using fx::effects::TapeDelay;
using fx::test::Signal;

namespace {
void testTheConfiguredCharacterHoldsTheConfiguredValues() {
    const TapeCharacter character = TapeCharacter::configured();
    TEST_ASSERT_TRUE(character.wowDepth == fx::delay::WOW_DEPTH);
    TEST_ASSERT_TRUE(character.wowRateHz == fx::delay::WOW_RATE_HZ);
    TEST_ASSERT_TRUE(character.flutterDepth == fx::delay::FLUTTER_DEPTH);
    TEST_ASSERT_TRUE(character.flutterRateHz == fx::delay::FLUTTER_RATE_HZ);
    TEST_ASSERT_TRUE(character.driftDepth == fx::delay::WOBBLE_DRIFT_DEPTH);
    TEST_ASSERT_TRUE(character.driftHz == fx::delay::WOBBLE_DRIFT_HZ);
    TEST_ASSERT_TRUE(character.saturation == fx::delay::LOOP_SATURATION);
    TEST_ASSERT_TRUE(character.loopLowpassHz == fx::delay::DELAY_LOOP_LOWPASS_HZ);
}

// Jakub's choice (2026-12-15): the box's repeats saturate on the cubic.
void testTheConfiguredCharacterSaturatesOnTheCubic() {
    TEST_ASSERT_TRUE(TapeCharacter::configured().saturation == LoopSaturation::Cubic);
}

void testNoneHasNoWobbleAndTheKneeClip() {
    const TapeCharacter character = TapeCharacter::none();
    TEST_ASSERT_TRUE(character.wowDepth == 0.0f);
    TEST_ASSERT_TRUE(character.flutterDepth == 0.0f);
    TEST_ASSERT_TRUE(character.driftDepth == 0.0f);
    TEST_ASSERT_TRUE(character.saturation == LoopSaturation::Knee);
    TEST_ASSERT_TRUE(character.loopLowpassHz == fx::delay::DELAY_LOOP_LOWPASS_HZ);
}

// Every wobble field a value of its own, so a field taken from the wrong place shows. Exact in float where they add.
TapeCharacter withDistinctWobble() {
    TapeCharacter character = TapeCharacter::configured();
    character.wowDepth = 0.001f;
    character.wowRateHz = 0.7f;
    character.flutterDepth = 0.002f;
    character.flutterRateHz = 9.0f;
    character.driftDepth = 0.004f;
    character.driftHz = 2.5f;
    return character;
}

void testTheWobbleSettingsTakeTheWowFlutterAndDriftFieldsInOrder() {
    const TapeCharacter character = withDistinctWobble();
    const fx::dsp::TapeWobble::Settings settings = character.wobble();
    TEST_ASSERT_TRUE_MESSAGE(settings.wowDepth == character.wowDepth, "wow depth");
    TEST_ASSERT_TRUE_MESSAGE(settings.wowRateHz == character.wowRateHz, "wow rate");
    TEST_ASSERT_TRUE_MESSAGE(settings.flutterDepth == character.flutterDepth, "flutter depth");
    TEST_ASSERT_TRUE_MESSAGE(settings.flutterRateHz == character.flutterRateHz, "flutter rate");
    TEST_ASSERT_TRUE_MESSAGE(settings.driftDepth == character.driftDepth, "drift depth");
    TEST_ASSERT_TRUE_MESSAGE(settings.driftHz == character.driftHz, "drift corner");
}

void testTheWobbleDepthSumAddsTheWowFlutterAndDriftDepths() {
    const TapeCharacter character = withDistinctWobble();
    TEST_ASSERT_TRUE(character.wobbleDepthSum() == character.wowDepth + character.flutterDepth + character.driftDepth);
}

// With nothing to scale (no share makes 0 reach the maximum) every field stays as it was.
void testWithEveryDepthZeroTheWobbleAtMaximumIsTheCharacterUnchanged() {
    TapeCharacter still = withDistinctWobble();
    still.wowDepth = 0.0f;
    still.flutterDepth = 0.0f;
    still.driftDepth = 0.0f;
    const TapeCharacter atMaximum = still.withWobbleAtMaximum();
    TEST_ASSERT_TRUE_MESSAGE(atMaximum.wowDepth == 0.0f, "wow depth");
    TEST_ASSERT_TRUE_MESSAGE(atMaximum.wowRateHz == still.wowRateHz, "wow rate");
    TEST_ASSERT_TRUE_MESSAGE(atMaximum.flutterDepth == 0.0f, "flutter depth");
    TEST_ASSERT_TRUE_MESSAGE(atMaximum.flutterRateHz == still.flutterRateHz, "flutter rate");
    TEST_ASSERT_TRUE_MESSAGE(atMaximum.driftDepth == 0.0f, "drift depth");
    TEST_ASSERT_TRUE_MESSAGE(atMaximum.driftHz == still.driftHz, "drift corner");
    TEST_ASSERT_TRUE_MESSAGE(atMaximum.saturation == still.saturation, "saturation");
    TEST_ASSERT_TRUE_MESSAGE(atMaximum.loopLowpassHz == still.loopLowpassHz, "loop low-pass corner");
}

// ---- T9c criterion 14: the delay keeps every setting of its character in range. Each test compares the output of a
// delay given an out-of-range setting with that of one given the value it must be kept at, sample for sample.

constexpr float MAX_DEPTH = fx::delay::TAPE_WOBBLE_MAX_DEPTH;
constexpr float HALF_MAX_DEPTH = MAX_DEPTH / 2.0f;
constexpr float FAR_TOO_MUCH = 1000.0f;
constexpr float NEGATIVE = -0.5f;
constexpr float INFINITE = std::numeric_limits<float>::infinity();
constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
constexpr float LOWEST_RATE_HZ = fx::delay::TAPE_WOBBLE_RATE_LOWEST_HZ;
constexpr float HIGHEST_RATE_HZ = fx::delay::TAPE_WOBBLE_RATE_HIGHEST_HZ;
constexpr float TOO_SLOW_HZ = LOWEST_RATE_HZ / 10.0f;
constexpr float HIGHEST_CORNER_HZ =
    fx::audio::HIGHEST_CORNER_PER_SAMPLE_RATE * static_cast<float>(fx::audio::SAMPLE_RATE_HZ);
// A loud burst through a short delay with feedback: the repeats show the wobble, the curve and the corner.
constexpr float RUN_SECONDS = 1.5f;
constexpr float BURST_HZ = 1000.0f;
constexpr float BURST_LEVEL = 0.8f;
constexpr size_t BURST_START = 100;
constexpr float BURST_SECONDS = 0.3f;
constexpr float DELAY_MS = 100.0f;
constexpr float FEEDBACK = 0.7f;
// A value of the enum that names neither interpolation, as a corrupted or future setting would.
constexpr auto NOT_AN_INTERPOLATION = static_cast<DelayInterpolation>(7);

Signal throughDelayWith(const TapeCharacter& character) {
    std::vector<float> memory(fx::effects::DELAY_MEMORY_FRAMES);
    std::vector<uint32_t> positions(fx::effects::DELAY_MEMORY_FRAMES);
    TapeDelay delay(memory.data(), positions.data(), memory.size(), character);
    delay.setSendGain(1.0f);
    delay.setLevel(1.0f);
    delay.setFeedback(FEEDBACK);
    delay.setDelayMs(DELAY_MS);
    const size_t frames = fx::test::framesFor(RUN_SECONDS);
    const Signal input =
        fx::test::sineBurst(frames, BURST_HZ, BURST_LEVEL, BURST_START, fx::test::framesFor(BURST_SECONDS), 0);
    Signal output;
    for (float sample : input) output.push_back(delay.process(sample));
    return output;
}

void assertKeptAt(const TapeCharacter& given, const TapeCharacter& keptAt, const char* what) {
    if (!(throughDelayWith(given) == throughDelayWith(keptAt))) fx::test::failWith("%s is not kept in range", what);
}

void assertMakesADifference(const TapeCharacter& character, const char* what) {
    if (!(throughDelayWith(character) != throughDelayWith(TapeCharacter::none())))
        fx::test::failWith("%s changes nothing, so the test proves nothing", what);
}

TapeCharacter withDepths(float wow, float flutter, float drift) {
    TapeCharacter character = TapeCharacter::none();
    character.wowDepth = wow;
    character.flutterDepth = flutter;
    character.driftDepth = drift;
    return character;
}

void testADepthAboveTheMaximumIsKeptAtTheMaximum() {
    for (float tooDeep : {FAR_TOO_MUCH, INFINITE}) {
        assertKeptAt(withDepths(tooDeep, 0.0f, 0.0f), withDepths(MAX_DEPTH, 0.0f, 0.0f), "the wow depth");
        assertKeptAt(withDepths(0.0f, tooDeep, 0.0f), withDepths(0.0f, MAX_DEPTH, 0.0f), "the flutter depth");
        assertKeptAt(withDepths(0.0f, 0.0f, tooDeep), withDepths(0.0f, 0.0f, MAX_DEPTH), "the drift depth");
    }
    assertMakesADifference(withDepths(MAX_DEPTH, 0.0f, 0.0f), "the wow depth");
    assertMakesADifference(withDepths(0.0f, MAX_DEPTH, 0.0f), "the flutter depth");
    assertMakesADifference(withDepths(0.0f, 0.0f, MAX_DEPTH), "the drift depth");
}

void testANegativeOrMissingDepthIsZero() {
    for (float notADepth : {NEGATIVE, -INFINITE, NOT_A_NUMBER}) {
        assertKeptAt(withDepths(notADepth, 0.0f, 0.0f), TapeCharacter::none(), "the wow depth");
        assertKeptAt(withDepths(0.0f, notADepth, 0.0f), TapeCharacter::none(), "the flutter depth");
        assertKeptAt(withDepths(0.0f, 0.0f, notADepth), TapeCharacter::none(), "the drift depth");
    }
}

// Two depths at the maximum add up to twice it: both are scaled by a half (exact in float).
void testDepthsAddingUpToMoreThanTheMaximumAreScaledDownTogether() {
    assertKeptAt(withDepths(MAX_DEPTH, MAX_DEPTH, 0.0f), withDepths(HALF_MAX_DEPTH, HALF_MAX_DEPTH, 0.0f), "the sum");
    assertKeptAt(withDepths(0.0f, INFINITE, INFINITE), withDepths(0.0f, HALF_MAX_DEPTH, HALF_MAX_DEPTH), "the sum");
}

// Each rate with its own depth, so it is heard.
void assertRateKept(float TapeCharacter::*rate, float TapeCharacter::*depth, const char* what) {
    const auto with = [rate, depth](float hz) {
        TapeCharacter character = TapeCharacter::none();
        character.*depth = HALF_MAX_DEPTH;
        character.*rate = hz;
        return character;
    };
    for (float tooFast : {FAR_TOO_MUCH, INFINITE}) assertKeptAt(with(tooFast), with(HIGHEST_RATE_HZ), what);
    for (float tooSlow : {TOO_SLOW_HZ, 0.0f, NEGATIVE, -INFINITE, NOT_A_NUMBER})
        assertKeptAt(with(tooSlow), with(LOWEST_RATE_HZ), what);
    TEST_ASSERT_TRUE_MESSAGE(throughDelayWith(with(HIGHEST_RATE_HZ)) != throughDelayWith(with(LOWEST_RATE_HZ)), what);
}

void testEachRateIsKeptBetweenTheLowestAndTheHighestAndNanGivesTheLowest() {
    assertRateKept(&TapeCharacter::wowRateHz, &TapeCharacter::wowDepth, "the wow rate");
    assertRateKept(&TapeCharacter::flutterRateHz, &TapeCharacter::flutterDepth, "the flutter rate");
    assertRateKept(&TapeCharacter::driftHz, &TapeCharacter::driftDepth, "the drift corner");
}

TapeCharacter withCorner(float hz) {
    TapeCharacter character = TapeCharacter::none();
    character.loopLowpassHz = hz;
    return character;
}

// As the loop low-pass keeps any corner: up to 0.45 of the sample rate, and 0 Hz for anything not above 0.
void testTheLoopLowpassCornerIsKeptAsTheLowpassKeepsIt() {
    for (float tooHigh : {FAR_TOO_MUCH * FAR_TOO_MUCH, INFINITE})
        assertKeptAt(withCorner(tooHigh), withCorner(HIGHEST_CORNER_HZ), "the loop low-pass corner");
    for (float notACorner : {NEGATIVE, NOT_A_NUMBER})
        assertKeptAt(withCorner(notACorner), withCorner(0.0f), "the loop low-pass corner");
}

// ---- T10 criterion 16: the interpolation of the tape character.

// The delay before T10 read linearly: the exact tests and the golden checksum keep it.
void testNoneReadsTheLineLinearly() {
    TEST_ASSERT_TRUE(TapeCharacter::none().interpolation == DelayInterpolation::Linear);
}

void testTheConfiguredCharacterReadsWithTheConfiguredInterpolation() {
    TEST_ASSERT_TRUE(TapeCharacter::configured().interpolation == fx::delay::DELAY_INTERPOLATION);
}

// With wow, so the read falls between frames and the two interpolations differ.
TapeCharacter wobblingWith(DelayInterpolation interpolation) {
    TapeCharacter character = withDepths(HALF_MAX_DEPTH, 0.0f, 0.0f);
    character.interpolation = interpolation;
    return character;
}

void testAnInterpolationThatIsNeitherIsKeptToLinear() {
    assertKeptAt(wobblingWith(NOT_AN_INTERPOLATION), wobblingWith(DelayInterpolation::Linear),
                 "an unknown interpolation");
    if (!(throughDelayWith(wobblingWith(DelayInterpolation::Hermite)) !=
          throughDelayWith(wobblingWith(DelayInterpolation::Linear))))
        fx::test::failWith("Hermite reads the wobbling tape as Linear does, so the test proves nothing");
}
}  // namespace

void runTapeCharacterTests() {
    RUN_TEST(testTheConfiguredCharacterHoldsTheConfiguredValues);
    RUN_TEST(testTheConfiguredCharacterSaturatesOnTheCubic);
    RUN_TEST(testNoneHasNoWobbleAndTheKneeClip);
    RUN_TEST(testTheWobbleSettingsTakeTheWowFlutterAndDriftFieldsInOrder);
    RUN_TEST(testTheWobbleDepthSumAddsTheWowFlutterAndDriftDepths);
    RUN_TEST(testWithEveryDepthZeroTheWobbleAtMaximumIsTheCharacterUnchanged);
    RUN_TEST(testADepthAboveTheMaximumIsKeptAtTheMaximum);
    RUN_TEST(testANegativeOrMissingDepthIsZero);
    RUN_TEST(testDepthsAddingUpToMoreThanTheMaximumAreScaledDownTogether);
    RUN_TEST(testEachRateIsKeptBetweenTheLowestAndTheHighestAndNanGivesTheLowest);
    RUN_TEST(testTheLoopLowpassCornerIsKeptAsTheLowpassKeepsIt);
    RUN_TEST(testNoneReadsTheLineLinearly);
    RUN_TEST(testTheConfiguredCharacterReadsWithTheConfiguredInterpolation);
    RUN_TEST(testAnInterpolationThatIsNeitherIsKeptToLinear);
}
