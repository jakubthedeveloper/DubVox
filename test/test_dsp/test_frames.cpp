#include <unity.h>

#include <cmath>
#include <cstddef>
#include <limits>

#include "dsp/frames.h"
#include "fx_config.h"

namespace {
// 899.64 frames: rounds up.
constexpr float TIME_ROUNDING_UP_MS = 20.4f;
// 18191.25 frames: rounds down.
constexpr float TIME_ROUNDING_DOWN_MS = 412.5f;
constexpr float NEGATIVE_TIME_MS = -5.0f;

// round(ms * fs / 1000), computed independently of the core, in double.
size_t expectedFrames(float ms) {
    const double sampleRateHz = fx::audio::SAMPLE_RATE_HZ;
    return static_cast<size_t>(std::lround(static_cast<double>(ms) * sampleRateHz / 1000.0));
}

void testATimeIsRoundedToTheNearestFrameUpAndDown() {
    TEST_ASSERT_EQUAL_size_t(expectedFrames(TIME_ROUNDING_UP_MS), fx::dsp::framesForMs(TIME_ROUNDING_UP_MS));
    TEST_ASSERT_EQUAL_size_t(expectedFrames(TIME_ROUNDING_DOWN_MS), fx::dsp::framesForMs(TIME_ROUNDING_DOWN_MS));
}

void testANegativeTimeIsZeroFrames() {
    TEST_ASSERT_EQUAL_size_t(0, fx::dsp::framesForMs(NEGATIVE_TIME_MS));
}

void testNanIsZeroFrames() {
    TEST_ASSERT_EQUAL_size_t(0, fx::dsp::framesForMs(std::numeric_limits<float>::quiet_NaN()));
}
}  // namespace

void runFramesTests() {
    RUN_TEST(testATimeIsRoundedToTheNearestFrameUpAndDown);
    RUN_TEST(testANegativeTimeIsZeroFrames);
    RUN_TEST(testNanIsZeroFrames);
}
