#include <unity.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include "device/sample_format.h"
#include "device_config.h"

using namespace fx::device;

namespace {
constexpr float SIXTEEN_BIT_SCALE = 32768.0f;
constexpr float TWENTY_FOUR_BIT_SCALE = 8388608.0f;
constexpr int32_t SIXTEEN_BIT_MAX = 32767;
constexpr int32_t SIXTEEN_BIT_MIN = -32768;
constexpr int32_t TWENTY_FOUR_BIT_MAX = 8388607;
constexpr int32_t TWENTY_FOUR_BIT_MIN = -8388608;
// The float just below one half: the one value where a plain "add 0.5 and truncate" would round up.
constexpr float JUST_BELOW_HALF = 0.49999997f;

float sixteenBits(float codecUnits) { return codecUnits / SIXTEEN_BIT_SCALE; }
int32_t sample16(float value) { return toSample(value, SampleBits::Sixteen); }
int32_t sample24(float value) { return toSample(value, SampleBits::TwentyFour); }

void testEverySixteenBitSampleComesBackUnchanged() {
    for (int32_t sample = SIXTEEN_BIT_MIN; sample <= SIXTEEN_BIT_MAX; ++sample) {
        const int32_t back = sample16(toFloat(sample, SampleBits::Sixteen));
        if (back != sample) TEST_FAIL_MESSAGE("a 16-bit sample did not come back unchanged");
    }
}

void testMostNegativeSampleIsExactlyMinusOne() {
    TEST_ASSERT_EQUAL_FLOAT(-1.0f, toFloat(SIXTEEN_BIT_MIN, SampleBits::Sixteen));
}

void testQuarterOfFullScaleIsExactlyOneHalf() {
    TEST_ASSERT_EQUAL_FLOAT(0.5f, toFloat(16384, SampleBits::Sixteen));
}

void testSaturatesAtTheEndsInsteadOfWrapping() {
    TEST_ASSERT_EQUAL_INT32(SIXTEEN_BIT_MAX, sample16(1.5f));
    TEST_ASSERT_EQUAL_INT32(SIXTEEN_BIT_MIN, sample16(-1.5f));
    TEST_ASSERT_EQUAL_INT32(SIXTEEN_BIT_MAX, sample16(1.0f));
}

void testInfinitiesGiveTheEnds() {
    const float infinity = std::numeric_limits<float>::infinity();
    TEST_ASSERT_EQUAL_INT32(SIXTEEN_BIT_MAX, sample16(infinity));
    TEST_ASSERT_EQUAL_INT32(SIXTEEN_BIT_MIN, sample16(-infinity));
}

void testNotANumberGivesZero() { TEST_ASSERT_EQUAL_INT32(0, sample16(std::numeric_limits<float>::quiet_NaN())); }

void testRoundsToTheNearestSample() {
    TEST_ASSERT_EQUAL_INT32(3, sample16(sixteenBits(3.4f)));
    TEST_ASSERT_EQUAL_INT32(4, sample16(sixteenBits(3.6f)));
    TEST_ASSERT_EQUAL_INT32(-3, sample16(sixteenBits(-3.4f)));
    TEST_ASSERT_EQUAL_INT32(-4, sample16(sixteenBits(-3.6f)));
}

void testHalvesGoAwayFromZero() {
    TEST_ASSERT_EQUAL_INT32(1, sample16(sixteenBits(0.5f)));
    TEST_ASSERT_EQUAL_INT32(-1, sample16(sixteenBits(-0.5f)));
    TEST_ASSERT_EQUAL_INT32(3, sample16(sixteenBits(2.5f)));
    TEST_ASSERT_EQUAL_INT32(-3, sample16(sixteenBits(-2.5f)));
}

void testJustBelowOneHalfGivesZero() {
    TEST_ASSERT_EQUAL_INT32(0, sample16(sixteenBits(JUST_BELOW_HALF)));
    TEST_ASSERT_EQUAL_INT32(0, sample16(sixteenBits(-JUST_BELOW_HALF)));
}

void testTwentyFourBitFullScaleIsTwoToTheTwentyThird() {
    TEST_ASSERT_EQUAL_FLOAT(-1.0f, toFloat(TWENTY_FOUR_BIT_MIN, SampleBits::TwentyFour));
    TEST_ASSERT_EQUAL_FLOAT(0.5f, toFloat(1 << 22, SampleBits::TwentyFour));
}

void testTwentyFourBitSaturatesAtItsEnds() {
    TEST_ASSERT_EQUAL_INT32(TWENTY_FOUR_BIT_MAX, sample24(1.5f));
    TEST_ASSERT_EQUAL_INT32(TWENTY_FOUR_BIT_MIN, sample24(-1.5f));
    TEST_ASSERT_EQUAL_INT32(TWENTY_FOUR_BIT_MAX, sample24(std::numeric_limits<float>::infinity()));
    TEST_ASSERT_EQUAL_INT32(TWENTY_FOUR_BIT_MIN, sample24(-std::numeric_limits<float>::infinity()));
}

void testTwentyFourBitFollowsTheSameRounding() {
    TEST_ASSERT_EQUAL_INT32(0, sample24(JUST_BELOW_HALF / TWENTY_FOUR_BIT_SCALE));
    TEST_ASSERT_EQUAL_INT32(1, sample24(0.5f / TWENTY_FOUR_BIT_SCALE));
    TEST_ASSERT_EQUAL_INT32(-3, sample24(-2.5f / TWENTY_FOUR_BIT_SCALE));
    TEST_ASSERT_EQUAL_INT32(0, sample24(std::numeric_limits<float>::quiet_NaN()));
}

void testTwentyFourBitSamplesNearTheEndsComeBack() {
    for (int32_t sample : {TWENTY_FOUR_BIT_MIN, TWENTY_FOUR_BIT_MIN + 1, -1, 0, 1, 12345, TWENTY_FOUR_BIT_MAX - 1,
                           TWENTY_FOUR_BIT_MAX}) {
        TEST_ASSERT_EQUAL_INT32(sample, sample24(toFloat(sample, SampleBits::TwentyFour)));
    }
}

constexpr size_t BLOCK = fx::audio::BLOCK_FRAMES;
constexpr size_t SLOTS = audio_io::SLOTS;

void testBlockInTakesOnlyTheChosenSlot() {
    int16_t frames[BLOCK * SLOTS];
    for (size_t frame = 0; frame < BLOCK; ++frame) {
        frames[frame * SLOTS] = static_cast<int16_t>(frame);
        frames[frame * SLOTS + 1] = static_cast<int16_t>(-1000 - static_cast<int>(frame));
    }
    float input[BLOCK];
    float other[BLOCK];
    toFloatBlock(frames, BLOCK, audio_io::INPUT_SLOT, input);
    toFloatBlock(frames, BLOCK, 0, other);
    for (size_t frame = 0; frame < BLOCK; ++frame) {
        TEST_ASSERT_EQUAL_FLOAT(static_cast<float>(-1000 - static_cast<int>(frame)) / SIXTEEN_BIT_SCALE, input[frame]);
        TEST_ASSERT_EQUAL_FLOAT(static_cast<float>(frame) / SIXTEEN_BIT_SCALE, other[frame]);
    }
}

void testBlockOutWritesTheSampleIntoBothSlots() {
    float samples[BLOCK];
    for (size_t frame = 0; frame < BLOCK; ++frame) samples[frame] = sixteenBits(static_cast<float>(frame) - 20.0f);
    int16_t frames[BLOCK * SLOTS] = {};
    toFramesBlock(samples, BLOCK, frames);
    for (size_t frame = 0; frame < BLOCK; ++frame) {
        const int16_t expected = static_cast<int16_t>(static_cast<int>(frame) - 20);
        TEST_ASSERT_EQUAL_INT16(expected, frames[frame * SLOTS]);
        TEST_ASSERT_EQUAL_INT16(expected, frames[frame * SLOTS + 1]);
    }
}

void testEverySixteenBitValueRoundTripsThroughTheBlockConversions() {
    constexpr size_t VALUES = 65536;
    std::vector<int16_t> original(VALUES * SLOTS);
    for (size_t i = 0; i < VALUES; ++i) {
        const int16_t value = static_cast<int16_t>(static_cast<int32_t>(i) - 32768);
        original[i * SLOTS] = 7;
        original[i * SLOTS + 1] = value;
    }
    std::vector<int16_t> back(VALUES * SLOTS);
    std::vector<float> floats(BLOCK);
    for (size_t start = 0; start < VALUES; start += BLOCK) {
        toFloatBlock(&original[start * SLOTS], BLOCK, audio_io::INPUT_SLOT, floats.data());
        toFramesBlock(floats.data(), BLOCK, &back[start * SLOTS]);
    }
    for (size_t i = 0; i < VALUES; ++i) {
        if (back[i * SLOTS] != original[i * SLOTS + 1] || back[i * SLOTS + 1] != original[i * SLOTS + 1]) {
            TEST_FAIL_MESSAGE("a 16-bit value did not round-trip through the block conversions");
        }
    }
}
}  // namespace

void runSampleFormatTests() {
    RUN_TEST(testEverySixteenBitSampleComesBackUnchanged);
    RUN_TEST(testMostNegativeSampleIsExactlyMinusOne);
    RUN_TEST(testQuarterOfFullScaleIsExactlyOneHalf);
    RUN_TEST(testSaturatesAtTheEndsInsteadOfWrapping);
    RUN_TEST(testInfinitiesGiveTheEnds);
    RUN_TEST(testNotANumberGivesZero);
    RUN_TEST(testRoundsToTheNearestSample);
    RUN_TEST(testHalvesGoAwayFromZero);
    RUN_TEST(testJustBelowOneHalfGivesZero);
    RUN_TEST(testTwentyFourBitFullScaleIsTwoToTheTwentyThird);
    RUN_TEST(testTwentyFourBitSaturatesAtItsEnds);
    RUN_TEST(testTwentyFourBitFollowsTheSameRounding);
    RUN_TEST(testTwentyFourBitSamplesNearTheEndsComeBack);
    RUN_TEST(testBlockInTakesOnlyTheChosenSlot);
    RUN_TEST(testBlockOutWritesTheSampleIntoBothSlots);
    RUN_TEST(testEverySixteenBitValueRoundTripsThroughTheBlockConversions);
}
