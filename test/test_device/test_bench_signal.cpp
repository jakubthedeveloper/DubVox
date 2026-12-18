#include <unity.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "analyzers.h"
#include "device/bench_cases.h"
#include "device/bench_signal.h"
#include "fx_config.h"
#include "generators.h"

using namespace fx::device;

namespace {
constexpr size_t SIGNAL_FRAMES = 44100;
constexpr uint32_t NOISE_SEED = 1;
// The stand-in is normalised to its peak, so it must reach it almost exactly.
constexpr float VOWEL_PEAK_MARGIN = 0.1f;
// The pitch is measured from zero crossings over one second.
constexpr float PITCH_TOLERANCE = 0.01f;

fx::test::Signal filledInBlocksOf(BenchSignal& signal, size_t blockFrames, size_t frames) {
    fx::test::Signal result(frames);
    for (size_t at = 0; at < frames; at += blockFrames) signal.fill(&result[at], std::min(blockFrames, frames - at));
    return result;
}

void assertSameBits(const fx::test::Signal& expected, const fx::test::Signal& actual) {
    TEST_ASSERT_EQUAL(expected.size(), actual.size());
    TEST_ASSERT_EQUAL_MEMORY(expected.data(), actual.data(), expected.size() * sizeof(float));
}

void testNoiseInBlocksOfTheBoxEqualsTheHostNoiseBitForBit() {
    BenchSignal noise(BenchInput::Noise, NOISE_SEED);
    const auto device = filledInBlocksOf(noise, fx::audio::BLOCK_FRAMES, SIGNAL_FRAMES);
    assertSameBits(fx::test::whiteNoise(SIGNAL_FRAMES, 1.0f, NOISE_SEED), device);
}

void testNoiseInOddBlocksEqualsTheHostNoiseBitForBit() {
    constexpr size_t ODD_BLOCK_FRAMES = 37;
    BenchSignal noise(BenchInput::Noise, NOISE_SEED);
    const auto device = filledInBlocksOf(noise, ODD_BLOCK_FRAMES, SIGNAL_FRAMES);
    assertSameBits(fx::test::whiteNoise(SIGNAL_FRAMES, 1.0f, NOISE_SEED), device);
}

void testSilenceIsExactZeros() {
    BenchSignal silence(BenchInput::Silence, NOISE_SEED);
    std::vector<float> block(fx::audio::BLOCK_FRAMES, 1.0f);
    silence.fill(block.data(), block.size());
    for (float sample : block) TEST_ASSERT_EQUAL_FLOAT(0.0f, sample);
}

void testVowelPeaksAtHalfScaleAndNeverAbove() {
    BenchSignal vowel(BenchInput::Vowel, NOISE_SEED);
    const auto device = filledInBlocksOf(vowel, fx::audio::BLOCK_FRAMES, SIGNAL_FRAMES);
    const float peak = fx::test::peak(device);
    TEST_ASSERT_TRUE(peak <= BENCH_VOWEL_PEAK);
    TEST_ASSERT_TRUE(peak > BENCH_VOWEL_PEAK - VOWEL_PEAK_MARGIN);
}

void testVowelPitchIsTwoHundredTwentyHertz() {
    BenchSignal vowel(BenchInput::Vowel, NOISE_SEED);
    const auto device = filledInBlocksOf(vowel, fx::audio::BLOCK_FRAMES, SIGNAL_FRAMES);
    const auto pitch = fx::test::pitchHz(device);
    TEST_ASSERT_TRUE(pitch.has_value());
    TEST_ASSERT_FLOAT_WITHIN(BENCH_VOWEL_HZ * PITCH_TOLERANCE, BENCH_VOWEL_HZ, *pitch);
}

void testVowelStartsAtPhaseZeroAndRises() {
    BenchSignal vowel(BenchInput::Vowel, NOISE_SEED);
    float first[2];
    vowel.fill(first, 2);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, first[0]);
    TEST_ASSERT_TRUE(first[1] > 0.0f);
}

void testVowelDoesNotDependOnTheBlockSize() {
    BenchSignal inBoxBlocks(BenchInput::Vowel, NOISE_SEED);
    BenchSignal inOddBlocks(BenchInput::Vowel, NOISE_SEED);
    assertSameBits(filledInBlocksOf(inBoxBlocks, fx::audio::BLOCK_FRAMES, SIGNAL_FRAMES),
                   filledInBlocksOf(inOddBlocks, 37, SIGNAL_FRAMES));
}
}  // namespace

void runBenchSignalTests() {
    RUN_TEST(testNoiseInBlocksOfTheBoxEqualsTheHostNoiseBitForBit);
    RUN_TEST(testNoiseInOddBlocksEqualsTheHostNoiseBitForBit);
    RUN_TEST(testSilenceIsExactZeros);
    RUN_TEST(testVowelPeaksAtHalfScaleAndNeverAbove);
    RUN_TEST(testVowelPitchIsTwoHundredTwentyHertz);
    RUN_TEST(testVowelStartsAtPhaseZeroAndRises);
    RUN_TEST(testVowelDoesNotDependOnTheBlockSize);
}
