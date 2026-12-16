#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <initializer_list>

#include "audio_signal.h"
#include "dsp/smoother.h"
#include "fx_config.h"
#include "tail_bounds.h"

using fx::dsp::Smoother;

namespace {
constexpr float SETTLED_VALUE = 0.37f;
constexpr size_t SETTLED_FRAMES = 10000;
constexpr float STEP_LOW = 0.1f;
constexpr float STEP_HIGH = 0.9f;
// "Within 1 %" of the step, the meaning of every configured smoothing time.
constexpr double WITHIN_ONE_PERCENT = 0.01;
// The first frame within 1 % is the configured time rounded either way, and moves further with the float rounding of
// the coefficient keep = exp(-ln(100) / N): its resolution 2^-24 is a relative error of up to 2^-24 / (1 - keep), about
// 2^-24 N / ln(100), in N (1.1e-3, some 100 frames, at the longest legal smoothing, a 2000 ms TIME glide).
constexpr double ARRIVAL_TOLERANCE_MIN_FRAMES = 1.0;
constexpr double ARRIVAL_TOLERANCE_PER_FRAME = 2e-3;
constexpr double MS_PER_SECOND = 1000.0;
constexpr float FIRST_TARGET = 0.6f;
constexpr float SECOND_TARGET = 0.2f;
constexpr float FULL_SCALE = 1.0f;
// After the bound, the value is watched this many bounds more: it must stay exactly 0.
constexpr size_t STAYS_AT_ZERO_BOUNDS = 2;

// Every configured smoothing time, and the TIME glide that T9b builds on the same block.
constexpr float SMOOTHING_TIMES_MS[] = {fx::delay::SEND_SMOOTHING_MS, fx::delay::FEEDBACK_SMOOTHING_MS,
                                        fx::delay::LEVEL_SMOOTHING_MS, fx::delay::TIME_GLIDE_MS};

double framesOfMs(float ms) { return static_cast<double>(ms) * fx::test::SAMPLE_RATE_HZ_DOUBLE / MS_PER_SECOND; }

// A one-pole whose step reaches 1 % in T falls by exp(ln(0.01) / (T fs)) per sample, in double, independently of the
// core.
double fallPerSample(float msToWithinOnePercent) {
    return std::exp(std::log(WITHIN_ONE_PERCENT) / framesOfMs(msToWithinOnePercent));
}

// With target 0 the value falls by fallPerSample from `start` and is flushed below EXACT_ZERO_BELOW.
size_t framesToExactZero(float msToWithinOnePercent, double start) {
    return fx::test::framesToFallBelow(start, fallPerSample(msToWithinOnePercent), 1);
}

void failWithFrame(const char* what, size_t frame, double value) {
    char message[120];
    std::snprintf(message, sizeof message, "%s at frame %zu (value %.9f)", what, frame, value);
    TEST_FAIL_MESSAGE(message);
}

void testAfterResetItGivesExactlyTheValue() {
    Smoother smoother;
    smoother.setTimeMs(fx::delay::SEND_SMOOTHING_MS);
    smoother.reset(SETTLED_VALUE);
    TEST_ASSERT_TRUE(smoother.value() == SETTLED_VALUE);
    for (size_t n = 0; n < SETTLED_FRAMES; ++n) {
        if (!(smoother.next() == SETTLED_VALUE)) failWithFrame("left the value", n, smoother.value());
    }
}

double arrivalToleranceFrames(double frames) {
    return std::max(ARRIVAL_TOLERANCE_MIN_FRAMES, ARRIVAL_TOLERANCE_PER_FRAME * frames);
}

// A smoother at `from` given the target `to`, with the configured time.
Smoother stepping(float timeMs, float from, float to) {
    Smoother smoother;
    smoother.setTimeMs(timeMs);
    smoother.reset(from);
    smoother.setTarget(to);
    return smoother;
}

// The share of the step still left, negative once the value has gone past the target.
double leftOfTheStep(float from, float to, float value) {
    const double step = static_cast<double>(to) - static_cast<double>(from);
    return (static_cast<double>(to) - static_cast<double>(value)) / step;
}

size_t watchedFrames(float timeMs) { return static_cast<size_t>(2.0 * framesOfMs(timeMs)); }

void assertStepReachesOnePercentInTime(float timeMs, float from, float to) {
    Smoother smoother = stepping(timeMs, from, to);
    const double expectedFrames = framesOfMs(timeMs);
    size_t firstWithin = 0;
    for (size_t frame = 1; frame <= watchedFrames(timeMs) && firstWithin == 0; ++frame) {
        if (leftOfTheStep(from, to, smoother.next()) <= WITHIN_ONE_PERCENT) firstWithin = frame;
    }
    if (std::fabs(static_cast<double>(firstWithin) - expectedFrames) > arrivalToleranceFrames(expectedFrames)) {
        char message[120];
        std::snprintf(message, sizeof message, "%.0f ms: within 1 %% after %zu frames, expected %.1f", double{timeMs},
                      firstWithin, expectedFrames);
        TEST_FAIL_MESSAGE(message);
    }
}

void assertStepNeverGoesPastTheTarget(float timeMs, float from, float to) {
    Smoother smoother = stepping(timeMs, from, to);
    for (size_t frame = 1; frame <= watchedFrames(timeMs); ++frame) {
        const float value = smoother.next();
        if (leftOfTheStep(from, to, value) < 0.0) failWithFrame("went past the target", frame, value);
    }
}

void testAStepReachesWithinOnePercentInTheConfiguredTime() {
    for (float timeMs : SMOOTHING_TIMES_MS) {
        assertStepReachesOnePercentInTime(timeMs, STEP_LOW, STEP_HIGH);
        assertStepReachesOnePercentInTime(timeMs, STEP_HIGH, STEP_LOW);
    }
}

void testAStepNeverOvershootsTheTarget() {
    for (float timeMs : SMOOTHING_TIMES_MS) {
        assertStepNeverGoesPastTheTarget(timeMs, STEP_LOW, STEP_HIGH);
        assertStepNeverGoesPastTheTarget(timeMs, STEP_HIGH, STEP_LOW);
    }
}

void testWithTargetZeroItReachesExactZeroWithinTheBoundAndStaysThere() {
    for (float timeMs : SMOOTHING_TIMES_MS) {
        Smoother smoother;
        smoother.setTimeMs(timeMs);
        smoother.reset(FULL_SCALE);
        smoother.setTarget(0.0f);
        const size_t zeroFrom = fx::test::withTailMargin(framesToExactZero(timeMs, static_cast<double>(FULL_SCALE)));
        for (size_t frame = 1; frame <= (1 + STAYS_AT_ZERO_BOUNDS) * zeroFrom; ++frame) {
            const float value = smoother.next();
            if (frame >= zeroFrom && !(value == 0.0f)) failWithFrame("not exactly 0", frame, value);
        }
    }
}

void testTheFirstTargetIsTakenAtOnce() {
    Smoother smoother;
    smoother.setTimeMs(fx::delay::FEEDBACK_SMOOTHING_MS);
    smoother.setTarget(FIRST_TARGET);
    TEST_ASSERT_TRUE_MESSAGE(smoother.next() == FIRST_TARGET, "the first target was not taken at once");
}

void testALaterTargetGlides() {
    Smoother smoother;
    smoother.setTimeMs(fx::delay::FEEDBACK_SMOOTHING_MS);
    smoother.setTarget(FIRST_TARGET);
    smoother.setTarget(SECOND_TARGET);
    const float gliding = smoother.next();
    TEST_ASSERT_TRUE_MESSAGE(gliding < FIRST_TARGET && gliding > SECOND_TARGET, "the second target did not glide");
}
}  // namespace

void runSmootherTests() {
    RUN_TEST(testAfterResetItGivesExactlyTheValue);
    RUN_TEST(testAStepReachesWithinOnePercentInTheConfiguredTime);
    RUN_TEST(testAStepNeverOvershootsTheTarget);
    RUN_TEST(testWithTargetZeroItReachesExactZeroWithinTheBoundAndStaysThere);
    RUN_TEST(testTheFirstTargetIsTakenAtOnce);
    RUN_TEST(testALaterTargetGlides);
}
