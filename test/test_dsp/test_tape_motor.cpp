#include <unity.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <initializer_list>

#include "audio_signal.h"
#include "dsp/tape_motor.h"
#include "fx_config.h"
#include "tail_bounds.h"

using fx::dsp::TapeMotor;

namespace {
constexpr size_t BEFORE_THE_FIRST_TARGET_FRAMES = 1;
// The TIME ends in frames, computed in double independently of the core, and a target that arrives mid-glide.
constexpr double MS_PER_SECOND = 1000.0;
constexpr double WITHIN_ONE_PERCENT = 0.01;
constexpr size_t SECOND_TARGET_AFTER_FRAMES = 3000;
constexpr size_t FRAMES_WATCHED = 30000;
constexpr size_t MID_GLIDE_DELAY_FRAMES = 20000;
// The share the speed may move in one frame is (1 - keep), keep from TIME_GLIDE_MS in double: these tests take nothing
// from the implementation. The motor's keep is a float (a relative error of up to 2^-25 / (1 - keep), 9e-5 at 300 ms)
// and its glide share rounds by 2^-24 a frame (1.7e-4 of the move): 1e-3 of the move covers both. The speed is a whole
// number of units: one more for the truncation. (A single frame tolerates the float keep; a whole glide adds it up to
// 0.69 frame of delay, so the glide models of the read head and the delay take the keep from the Smoother.)
constexpr double MOVE_ROUNDING_SHARE = 1e-3;
constexpr double TRUNCATION_UNITS = 1.0;

size_t framesOfMs(float ms) {
    return static_cast<size_t>(std::lround(static_cast<double>(ms) * fx::test::SAMPLE_RATE_HZ_DOUBLE / MS_PER_SECOND));
}

// The speed of a delay of D frames, as the brief specifies it: 2^62 / D rounded up (L = 2^30 units in D frames, 32.32).
uint64_t speedOf(size_t delayFrames) { return ((uint64_t{1} << 62) + delayFrames - 1) / delayFrames; }

// The share of the distance to the target left after one frame, in double, from the configured glide time.
double keepPerFrame() {
    const double frames =
        static_cast<double>(fx::delay::TIME_GLIDE_MS) * fx::test::SAMPLE_RATE_HZ_DOUBLE / MS_PER_SECOND;
    return std::exp(std::log(WITHIN_ONE_PERCENT) / frames);
}

double asDouble(uint64_t speed) { return static_cast<double>(speed); }

void failAt(const char* what, size_t frame, double value, double limit) {
    char message[160];
    std::snprintf(message, sizeof message, "%s at frame %zu: %.6g, limit %.6g", what, frame, value, limit);
    TEST_FAIL_MESSAGE(message);
}

void testBeforeAnyTargetTheMotorRunsAtTheSpeedOfItsStartingDelay() {
    TapeMotor motor(BEFORE_THE_FIRST_TARGET_FRAMES);
    motor.advance();

    TEST_ASSERT_TRUE(motor.speed() == speedOf(BEFORE_THE_FIRST_TARGET_FRAMES));
}

void testTheFirstTargetIsTakenAtOnce() {
    for (float ms : {fx::delay::TIME_AT_KNOB_MIN_MS, fx::delay::TIME_AT_KNOB_MAX_MS}) {
        TapeMotor motor(BEFORE_THE_FIRST_TARGET_FRAMES);
        motor.setTargetDelayFrames(framesOfMs(ms));
        motor.advance();
        TEST_ASSERT_TRUE(motor.speed() == speedOf(framesOfMs(ms)));
    }
}

// One frame of a glide: the speed moves towards the target, never past it, by at most (1 - keep) of the distance.
void assertOneFrameOfInertia(uint64_t before, uint64_t after, uint64_t target, size_t frame) {
    const double distance = asDouble(target) - asDouble(before);
    const double move = asDouble(after) - asDouble(before);
    const double limit = (1.0 - keepPerFrame()) * std::fabs(distance) * (1.0 + MOVE_ROUNDING_SHARE) + TRUNCATION_UNITS;
    if (std::fabs(move) > limit) failAt("the speed jumped", frame, std::fabs(move), limit);
    if (move * distance < 0.0) failAt("the speed moved away from the target", frame, move, distance);
    if (std::fabs(move) > std::fabs(distance)) failAt("the speed passed the target", frame, move, distance);
}

// The speed is continuous: in one frame it moves at most (1 - keep) of its distance to the target, as a one-pole does,
// also in the frame the target arrives.
void testInOneFrameTheSpeedMovesAtMostTheOnePoleShareOfItsDistance() {
    TapeMotor motor(BEFORE_THE_FIRST_TARGET_FRAMES);
    motor.setTargetDelayFrames(framesOfMs(fx::delay::TIME_AT_KNOB_MAX_MS));
    motor.advance();
    const uint64_t target = speedOf(framesOfMs(fx::delay::TIME_AT_KNOB_MIN_MS));
    motor.setTargetDelayFrames(framesOfMs(fx::delay::TIME_AT_KNOB_MIN_MS));
    bool moved = false;
    for (size_t n = 0; n < FRAMES_WATCHED; ++n) {
        const uint64_t before = motor.speed();
        motor.advance();
        assertOneFrameOfInertia(before, motor.speed(), target, n);
        moved = moved || motor.speed() != before;
    }
    TEST_ASSERT_TRUE_MESSAGE(moved, "the speed never moved");
}

// The glide share flushes to exact 0 by then (tail_bounds, from 1 at the one-pole's fall per frame).
size_t framesToTheExactTarget() {
    return fx::test::withTailMargin(fx::test::framesToFallBelow(1.0, keepPerFrame(), 1));
}

// A new target mid-glide starts from the speed of the moment, under the same per-frame bound, and the motor then
// reaches the new target's speed exactly. Here the new target lies behind the speed, so the glide turns round.
void testANewTargetMidGlideStartsFromTheSpeedOfTheMomentAndReachesTheNewSpeed() {
    TapeMotor motor(BEFORE_THE_FIRST_TARGET_FRAMES);
    motor.setTargetDelayFrames(framesOfMs(fx::delay::TIME_AT_KNOB_MAX_MS));
    motor.setTargetDelayFrames(framesOfMs(fx::delay::TIME_AT_KNOB_MIN_MS));
    for (size_t n = 0; n < SECOND_TARGET_AFTER_FRAMES; ++n) motor.advance();
    TEST_ASSERT_TRUE_MESSAGE(motor.speed() > speedOf(MID_GLIDE_DELAY_FRAMES), "the new target is not behind the speed");

    motor.setTargetDelayFrames(MID_GLIDE_DELAY_FRAMES);
    const uint64_t target = speedOf(MID_GLIDE_DELAY_FRAMES);
    const size_t frames = framesToTheExactTarget();
    for (size_t n = 0; n < frames; ++n) {
        const uint64_t before = motor.speed();
        motor.advance();
        assertOneFrameOfInertia(before, motor.speed(), target, n);
    }
    TEST_ASSERT_TRUE_MESSAGE(motor.speed() == target, "the mid-glide target was not reached exactly");
}
}  // namespace

void runTapeMotorTests() {
    RUN_TEST(testBeforeAnyTargetTheMotorRunsAtTheSpeedOfItsStartingDelay);
    RUN_TEST(testTheFirstTargetIsTakenAtOnce);
    RUN_TEST(testInOneFrameTheSpeedMovesAtMostTheOnePoleShareOfItsDistance);
    RUN_TEST(testANewTargetMidGlideStartsFromTheSpeedOfTheMomentAndReachesTheNewSpeed);
}
