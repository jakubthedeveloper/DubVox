#include <unity.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "dsp/xorshift_noise.h"

using fx::dsp::XorshiftNoise;

namespace {
constexpr uint32_t SEED = 12345;
constexpr uint32_t OTHER_SEED = 54321;
constexpr size_t VALUES_COMPARED = 10000;
constexpr size_t VALUES_MEASURED = 1000000;
// Uniform on [-1, 1): mean 0, variance 1/3. Over a million values the standard error of the mean is 6e-4 and that of
// the variance 3e-4: 0.01 is far outside chance and still sees a skewed or narrowed generator.
constexpr double EXPECTED_VARIANCE = 1.0 / 3.0;
constexpr double MOMENT_TOLERANCE = 0.01;
constexpr uint32_t ZERO_SEED = 0;
constexpr size_t VALUES_AFTER_A_ZERO_SEED = 100;

void testTheSameSeedGivesTheSameSequence() {
    XorshiftNoise first(SEED);
    XorshiftNoise second(SEED);
    for (size_t n = 0; n < VALUES_COMPARED; ++n)
        TEST_ASSERT_TRUE_MESSAGE(first.next() == second.next(), "two generators with one seed differ");
}

void testAnotherSeedGivesAnotherSequence() {
    XorshiftNoise first(SEED);
    XorshiftNoise other(OTHER_SEED);
    bool differs = false;
    for (size_t n = 0; n < VALUES_COMPARED; ++n) differs = first.next() != other.next() || differs;
    TEST_ASSERT_TRUE_MESSAGE(differs, "another seed gives the same sequence");
}

void testEveryValueIsInMinusOneToOne() {
    XorshiftNoise noise(SEED);
    for (size_t n = 0; n < VALUES_MEASURED; ++n) {
        const float value = noise.next();
        TEST_ASSERT_TRUE_MESSAGE(value >= -1.0f && value < 1.0f, "a value outside [-1, 1)");
    }
}

struct Moments {
    double mean;
    double variance;
};

Moments momentsOfAMillionValues() {
    XorshiftNoise noise(SEED);
    double sum = 0.0;
    double sumOfSquares = 0.0;
    for (size_t n = 0; n < VALUES_MEASURED; ++n) {
        const double value = static_cast<double>(noise.next());
        sum += value;
        sumOfSquares += value * value;
    }
    const double count = static_cast<double>(VALUES_MEASURED);
    const double mean = sum / count;
    return {mean, sumOfSquares / count - mean * mean};
}

void testTheMeanIsThatOfUniformNoise() {
    const double mean = momentsOfAMillionValues().mean;
    char message[80];
    std::snprintf(message, sizeof message, "mean %.5f", mean);
    TEST_ASSERT_TRUE_MESSAGE(std::fabs(mean) <= MOMENT_TOLERANCE, message);
}

void testTheVarianceIsThatOfUniformNoise() {
    const double variance = momentsOfAMillionValues().variance;
    char message[80];
    std::snprintf(message, sizeof message, "variance %.5f, expected %.5f", variance, EXPECTED_VARIANCE);
    TEST_ASSERT_TRUE_MESSAGE(std::fabs(variance - EXPECTED_VARIANCE) <= MOMENT_TOLERANCE, message);
}

void testASeedOfZeroStillGivesNoise() {
    XorshiftNoise noise(ZERO_SEED);
    const float first = noise.next();
    bool moves = false;
    for (size_t n = 1; n < VALUES_AFTER_A_ZERO_SEED; ++n) moves = moves || noise.next() != first;
    TEST_ASSERT_TRUE_MESSAGE(moves, "a seed of 0 gives a constant");
}
}  // namespace

void runXorshiftNoiseTests() {
    RUN_TEST(testTheSameSeedGivesTheSameSequence);
    RUN_TEST(testAnotherSeedGivesAnotherSequence);
    RUN_TEST(testEveryValueIsInMinusOneToOne);
    RUN_TEST(testTheMeanIsThatOfUniformNoise);
    RUN_TEST(testTheVarianceIsThatOfUniformNoise);
    RUN_TEST(testASeedOfZeroStillGivesNoise);
}
