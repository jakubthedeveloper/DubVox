#include <unity.h>

#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <limits>

#include "dsp/soft_clip.h"
#include "fx_config.h"

using fx::output::OUTPUT_CEILING;
using fx::output::OUTPUT_SOFT_CLIP_KNEE;

namespace {
constexpr size_t STEPS = 1001;
// The range the curve is checked over: far into the bend, where tanh is within float rounding of 1.
constexpr float WIDE_RANGE = 4.0f;
constexpr float HUGE_INPUT = 1e6f;
// The step the slope is measured over on either side of the knee.
constexpr float SLOPE_STEP = 1e-3f;
// A corner would show as a jump of order 1 in the slope; the tanh bend changes it by about
// (step / (ceiling - knee))^2 / 3 over one step, float rounding of the differences by about 1e-4.
constexpr float SLOPE_JUMP_TOLERANCE = 0.01f;
// Inputs above the knee, from just above it to far into the bend.
constexpr float ABOVE_THE_KNEE[] = {0.7f, 0.9f, 1.5f, 3.0f};
// float tanh and float arithmetic against the curve in double: a few float roundings of values below 1.
constexpr float CURVE_TOLERANCE = 1e-6f;

// The output soft clip, the one the box uses.
constexpr fx::dsp::SoftClip OUTPUT_CLIP{OUTPUT_SOFT_CLIP_KNEE, OUTPUT_CEILING};

float softClip(float x) { return OUTPUT_CLIP.process(x); }

// k + (c - k) tanh((|x| - k) / (c - k)) with the sign of x, computed independently of the core, in double.
float curveInDouble(float x) {
    const double k = static_cast<double>(OUTPUT_SOFT_CLIP_KNEE);
    const double span = static_cast<double>(OUTPUT_CEILING) - k;
    const double magnitude = std::fabs(static_cast<double>(x));
    return static_cast<float>(std::copysign(k + span * std::tanh((magnitude - k) / span), static_cast<double>(x)));
}

// The n-th of STEPS evenly spaced values in -range..range, both ends included.
float evenlySpaced(size_t n, float range) {
    return -range + 2.0f * range * static_cast<float>(n) / static_cast<float>(STEPS - 1);
}

void testUpToTheKneeTheSoftClipIsExactlyTheIdentity() {
    for (size_t n = 0; n < STEPS; ++n) {
        const float x = evenlySpaced(n, OUTPUT_SOFT_CLIP_KNEE);
        TEST_ASSERT_TRUE_MESSAGE(softClip(x) == x, "not exactly the input below the knee");
    }
}

void testTheSoftClipIsOdd() {
    for (size_t n = 0; n < STEPS; ++n) {
        const float x = evenlySpaced(n, WIDE_RANGE);
        TEST_ASSERT_TRUE_MESSAGE(softClip(-x) == -softClip(x), "softClip(-x) is not -softClip(x)");
    }
}

void testTheSoftClipRisesMonotonically() {
    for (size_t n = 1; n < STEPS; ++n) {
        TEST_ASSERT_TRUE_MESSAGE(softClip(evenlySpaced(n, WIDE_RANGE)) >= softClip(evenlySpaced(n - 1, WIDE_RANGE)),
                                 "falls");
    }
}

void testTheSoftClipNeverGoesAboveTheCeiling() {
    for (size_t n = 0; n < STEPS; ++n) {
        const float y = softClip(evenlySpaced(n, WIDE_RANGE));
        TEST_ASSERT_TRUE_MESSAGE(std::fabs(y) <= OUTPUT_CEILING, "above the ceiling");
    }
}

void testTheSoftClipNeverGoesAboveTheCeilingForHugeOrInfiniteInput() {
    const float infinity = std::numeric_limits<float>::infinity();
    for (float x : {HUGE_INPUT, -HUGE_INPUT, infinity, -infinity}) {
        TEST_ASSERT_TRUE_MESSAGE(std::fabs(softClip(x)) <= OUTPUT_CEILING, "above the ceiling for a huge input");
    }
}

void testAboveTheKneeTheSoftClipFollowsTheTanhCurve() {
    for (float x : ABOVE_THE_KNEE) {
        TEST_ASSERT_FLOAT_WITHIN(CURVE_TOLERANCE, curveInDouble(x), softClip(x));
        TEST_ASSERT_FLOAT_WITHIN(CURVE_TOLERANCE, curveInDouble(-x), softClip(-x));
    }
}

void testAnInputAtTheCeilingComesOutBelowIt() {
    TEST_ASSERT_TRUE(softClip(OUTPUT_CEILING) < OUTPUT_CEILING);
}

void testTheSoftClipHasNoCornerAtTheKnee() {
    const float k = OUTPUT_SOFT_CLIP_KNEE;
    const float slopeBelow = (softClip(k) - softClip(k - SLOPE_STEP)) / SLOPE_STEP;
    const float slopeAbove = (softClip(k + SLOPE_STEP) - softClip(k)) / SLOPE_STEP;
    TEST_ASSERT_FLOAT_WITHIN(SLOPE_JUMP_TOLERANCE, slopeBelow, slopeAbove);
}
}  // namespace

void runSoftClipTests() {
    RUN_TEST(testUpToTheKneeTheSoftClipIsExactlyTheIdentity);
    RUN_TEST(testTheSoftClipIsOdd);
    RUN_TEST(testTheSoftClipRisesMonotonically);
    RUN_TEST(testTheSoftClipNeverGoesAboveTheCeiling);
    RUN_TEST(testTheSoftClipNeverGoesAboveTheCeilingForHugeOrInfiniteInput);
    RUN_TEST(testAboveTheKneeTheSoftClipFollowsTheTanhCurve);
    RUN_TEST(testAnInputAtTheCeilingComesOutBelowIt);
    RUN_TEST(testTheSoftClipHasNoCornerAtTheKnee);
}
