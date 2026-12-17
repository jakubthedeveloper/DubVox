#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <initializer_list>
#include <utility>

#include "audio_signal.h"
#include "dsp/smoother.h"
#include "fx_config.h"
#include "tail_bounds.h"

using fx::dsp::TwoStageSmoother;

namespace {
constexpr float STEP_LOW = 0.1f;
constexpr float STEP_HIGH = 0.9f;
// "Within 1 %" of the step, the meaning of every configured smoothing time.
constexpr double WITHIN_ONE_PERCENT = 0.01;
// As for Smoother: the configured time rounded either way, moved by the float rounding of the keep (about 2^-24 N /
// ln(100) of N frames); a glide stepped every N frames is only seen on its steps, so one step more.
constexpr double ARRIVAL_TOLERANCE_MIN_FRAMES = 1.0;
constexpr double ARRIVAL_TOLERANCE_PER_FRAME = 2e-3;
constexpr double MS_PER_SECOND = 1000.0;
constexpr float START_VALUE = 40.0f;
constexpr float FIRST_TARGET = 0.6f;
constexpr float SECOND_TARGET = 0.2f;
constexpr float FULL_SCALE = 1.0f;
constexpr size_t STAYS_AT_ZERO_BOUNDS = 2;
constexpr int EVERY_FRAME = 1;
// A step with no kink at its start moves first by a small share of its steepest move: about e times one stage's
// share per step, under 0.08 for the shortest time here (5 ms) stepped every frame; a one-pole's first move is its
// steepest (share 1).
constexpr float FIRST_MOVE_MAX_SHARE = 0.1f;
// The shortest and the longest legal TONE smoothing, and the configured one.
constexpr float SHORTEST_MS = 5.0f;
constexpr float LONGEST_MS = 500.0f;
constexpr float SMOOTHING_TIMES_MS[] = {SHORTEST_MS, fx::tone::TONE_SMOOTHING_MS, LONGEST_MS};
constexpr int FRAMES_PER_STEP[] = {EVERY_FRAME, fx::tone::TONE_COEFFICIENT_FRAMES};
// ln(100): a glide within 1 % of a step after T falls by at least 100 in each further T (one-pole: exactly; two in a
// row, (1 + x) e^-x: by e^-x (1 + (k + 1) x) / (1 + k x) <= e^-x (1 + x) = 0.01).
constexpr double LN_OF_ONE_HUNDRED = 4.605170185988091;

double framesOfMs(float ms) { return static_cast<double>(ms) * fx::test::SAMPLE_RATE_HZ_DOUBLE / MS_PER_SECOND; }

TwoStageSmoother stepping(float timeMs, int framesPerStep, float from, float to) {
    TwoStageSmoother smoother;
    smoother.setTimeMs(timeMs, framesPerStep);
    smoother.setTarget(from);
    smoother.setTarget(to);
    return smoother;
}

double leftOfTheStep(float from, float to, float value) {
    const double step = static_cast<double>(to) - static_cast<double>(from);
    return (static_cast<double>(to) - static_cast<double>(value)) / step;
}

size_t watchedSteps(float timeMs, int framesPerStep) {
    return static_cast<size_t>(3.0 * framesOfMs(timeMs) / static_cast<double>(framesPerStep)) + 1;
}

void failWith(const char* what, float timeMs, int framesPerStep, double value) {
    char message[140];
    std::snprintf(message, sizeof message, "%s: %.0f ms, %d frames per step: %.6f", what, double{timeMs},
                  framesPerStep, value);
    TEST_FAIL_MESSAGE(message);
}

void assertStepReachesOnePercentInTime(float timeMs, int framesPerStep, float from, float to) {
    TwoStageSmoother smoother = stepping(timeMs, framesPerStep, from, to);
    const double expectedFrames = framesOfMs(timeMs);
    double firstWithin = 0.0;
    for (size_t step = 1; step <= watchedSteps(timeMs, framesPerStep) && firstWithin == 0.0; ++step) {
        if (leftOfTheStep(from, to, smoother.next()) <= WITHIN_ONE_PERCENT) {
            firstWithin = static_cast<double>(step * static_cast<size_t>(framesPerStep));
        }
    }
    const double tolerance = std::max(ARRIVAL_TOLERANCE_MIN_FRAMES, ARRIVAL_TOLERANCE_PER_FRAME * expectedFrames) +
                             static_cast<double>(framesPerStep);
    if (std::fabs(firstWithin - expectedFrames) > tolerance) {
        failWith("frames to within 1 % off", timeMs, framesPerStep, firstWithin - expectedFrames);
    }
}

void testAStepReachesWithinOnePercentInTheConfiguredTime() {
    for (float timeMs : SMOOTHING_TIMES_MS) {
        for (int framesPerStep : FRAMES_PER_STEP) {
            assertStepReachesOnePercentInTime(timeMs, framesPerStep, STEP_LOW, STEP_HIGH);
            assertStepReachesOnePercentInTime(timeMs, framesPerStep, STEP_HIGH, STEP_LOW);
        }
    }
}

void testAStepNeverOvershootsTheTarget() {
    for (float timeMs : SMOOTHING_TIMES_MS) {
        for (int framesPerStep : FRAMES_PER_STEP) {
            for (auto [from, to] : {std::pair{STEP_LOW, STEP_HIGH}, std::pair{STEP_HIGH, STEP_LOW}}) {
                TwoStageSmoother smoother = stepping(timeMs, framesPerStep, from, to);
                for (size_t step = 1; step <= watchedSteps(timeMs, framesPerStep); ++step) {
                    const float value = smoother.next();
                    if (leftOfTheStep(from, to, value) < 0.0) failWith("went past", timeMs, framesPerStep, value);
                }
            }
        }
    }
}

void testAStepStartsWithoutAKink() {
    for (float timeMs : SMOOTHING_TIMES_MS) {
        TwoStageSmoother smoother = stepping(timeMs, EVERY_FRAME, STEP_LOW, STEP_HIGH);
        float before = STEP_LOW;
        float firstMove = 0.0f;
        float steepest = 0.0f;
        for (size_t step = 1; step <= watchedSteps(timeMs, EVERY_FRAME); ++step) {
            const float value = smoother.next();
            if (step == 1) firstMove = value - before;
            steepest = std::max(steepest, value - before);
            before = value;
        }
        if (!(steepest > 0.0f)) failWith("did not move", timeMs, EVERY_FRAME, steepest);
        if (firstMove > FIRST_MOVE_MAX_SHARE * steepest) {
            failWith("first move against the steepest", timeMs, EVERY_FRAME, firstMove / steepest);
        }
    }
}

void testBeforeTheFirstTargetItHoldsItsStartValue() {
    TwoStageSmoother smoother(START_VALUE);
    smoother.setTimeMs(fx::tone::TONE_SMOOTHING_MS);
    TEST_ASSERT_TRUE(smoother.value() == START_VALUE);
    TEST_ASSERT_TRUE(smoother.next() == START_VALUE);
}

void testTheFirstTargetIsTakenAtOnce() {
    for (int framesPerStep : FRAMES_PER_STEP) {
        TwoStageSmoother smoother(START_VALUE);
        smoother.setTimeMs(fx::tone::TONE_SMOOTHING_MS, framesPerStep);
        smoother.setTarget(FIRST_TARGET);
        TEST_ASSERT_TRUE_MESSAGE(smoother.next() == FIRST_TARGET, "the first target was not taken at once");
    }
}

void testALaterTargetGlides() {
    TwoStageSmoother smoother;
    smoother.setTimeMs(fx::tone::TONE_SMOOTHING_MS);
    smoother.setTarget(FIRST_TARGET);
    smoother.setTarget(SECOND_TARGET);
    const float gliding = smoother.next();
    TEST_ASSERT_TRUE_MESSAGE(gliding < FIRST_TARGET && gliding > SECOND_TARGET, "the second target did not glide");
}

// Fewer than one frame per step means nothing; 0 and below step every frame, as 1 does.
void testFramesPerStepBelowOneStepEveryFrame() {
    for (int framesPerStep : {0, -EVERY_FRAME}) {
        TwoStageSmoother given = stepping(fx::tone::TONE_SMOOTHING_MS, framesPerStep, STEP_LOW, STEP_HIGH);
        TwoStageSmoother everyFrame = stepping(fx::tone::TONE_SMOOTHING_MS, EVERY_FRAME, STEP_LOW, STEP_HIGH);
        for (size_t step = 1; step <= watchedSteps(fx::tone::TONE_SMOOTHING_MS, EVERY_FRAME); ++step) {
            const float value = given.next();
            if (!(value == everyFrame.next())) {
                failWith("not stepped every frame", fx::tone::TONE_SMOOTHING_MS, framesPerStep, value);
            }
        }
    }
}

// ln(1 / EXACT_ZERO_BELOW) / ln(100) smoothing times, from full scale, with the tail margin.
void testWithTargetZeroItReachesExactZeroWithinTheBoundAndStaysThere() {
    for (float timeMs : SMOOTHING_TIMES_MS) {
        for (int framesPerStep : FRAMES_PER_STEP) {
            TwoStageSmoother smoother = stepping(timeMs, framesPerStep, FULL_SCALE, 0.0f);
            const double times = std::log(1.0 / static_cast<double>(fx::audio::EXACT_ZERO_BELOW)) / LN_OF_ONE_HUNDRED;
            const size_t zeroFromFrame =
                fx::test::withTailMargin(static_cast<size_t>(std::ceil(times * framesOfMs(timeMs))));
            const size_t zeroFromStep = zeroFromFrame / static_cast<size_t>(framesPerStep) + 1;
            for (size_t step = 1; step <= (1 + STAYS_AT_ZERO_BOUNDS) * zeroFromStep; ++step) {
                const float value = smoother.next();
                if (step >= zeroFromStep && !(value == 0.0f)) failWith("not exactly 0", timeMs, framesPerStep, value);
            }
        }
    }
}
}  // namespace

void runTwoStageSmootherTests() {
    RUN_TEST(testAStepReachesWithinOnePercentInTheConfiguredTime);
    RUN_TEST(testAStepNeverOvershootsTheTarget);
    RUN_TEST(testAStepStartsWithoutAKink);
    RUN_TEST(testBeforeTheFirstTargetItHoldsItsStartValue);
    RUN_TEST(testTheFirstTargetIsTakenAtOnce);
    RUN_TEST(testALaterTargetGlides);
    RUN_TEST(testWithTargetZeroItReachesExactZeroWithinTheBoundAndStaysThere);
    RUN_TEST(testFramesPerStepBelowOneStepEveryFrame);
}
