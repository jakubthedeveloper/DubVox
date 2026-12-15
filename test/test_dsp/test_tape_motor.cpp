#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <vector>

#include "audio_signal.h"
#include "dsp/delay_line.h"
#include "dsp/hermite_interpolator.h"
#include "dsp/linear_interpolator.h"
#include "dsp/tape_motor.h"
#include "dsp/tape_positions.h"
#include "dsp/tape_read_head.h"
#include "dsp/xorshift_noise.h"
#include "failure_messages.h"
#include "fx_config.h"
#include "tail_bounds.h"

using fx::dsp::TapeMotor;
using fx::test::failAtFrame;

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
    if (std::fabs(move) > limit) failAtFrame("the speed jumped", frame, std::fabs(move), limit);
    if (move * distance < 0.0) failAtFrame("the speed moved away from the target", frame, move, distance);
    if (std::fabs(move) > std::fabs(distance)) failAtFrame("the speed passed the target", frame, move, distance);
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

// ---- T9c: wow and flutter move the tape by a deviation from the motor speed.

constexpr float MAX_DEPTH = fx::delay::TAPE_WOBBLE_MAX_DEPTH;
constexpr double FRACTION_UNITS = 4294967296.0;  // 2^32: one tape unit in 32.32 fixed point
// A returned position is the integer part, so consecutive ones differ by the step within one unit. The offset is
// (d 2^32) (speed / 2^32), each truncated: the speed's dropped fraction costs under |d| 2^32 units of 32.32 (|d| <=
// 0.01 tape units), the deviation's under speed / 2^32 of them (speed / 2^64 tape units, under 1.2e-4 at the shortest
// TIME). Their sum, 0.0102, rounded up to 0.011 on top of the unit.
constexpr double STEP_TOLERANCE_UNITS = 1.0 + 0.011;
constexpr size_t DEVIATION_FRAMES = 20000;
// Deviations that cover the range: both ends, and two shares of the maximum that are not powers of two (one each way).
constexpr float A_THIRD = 1.0f / 3.0f;
constexpr float A_SEVENTH = 1.0f / 7.0f;
constexpr float DEVIATIONS_CHECKED[] = {MAX_DEPTH, A_THIRD * MAX_DEPTH, -MAX_DEPTH, -A_SEVENTH * MAX_DEPTH};
// The pattern of the forward test: a random deviation every RANDOM_EVERY_FRAMES frames; of the others, the fastest
// every FASTEST_EVERY_FRAMES frames and the slowest otherwise, so the tape jumps between its extremes.
constexpr size_t RANDOM_EVERY_FRAMES = 2;
constexpr size_t FASTEST_EVERY_FRAMES = 3;
constexpr uint32_t DEVIATION_SEED = 7;
constexpr float FAR_BEYOND_THE_MAXIMUM = 10.0f;
constexpr size_t ONE_FRAME_DELAY = 1;

// A motor's positions and speeds through its first target, then a glide to the other TIME end.
template <typename Advance>
std::vector<uint64_t> glideOf(Advance advance) {
    TapeMotor motor(BEFORE_THE_FIRST_TARGET_FRAMES);
    motor.setTargetDelayFrames(framesOfMs(fx::delay::TIME_AT_KNOB_MAX_MS));
    std::vector<uint64_t> trace;
    for (size_t n = 0; n < FRAMES_WATCHED; ++n) {
        if (n == SECOND_TARGET_AFTER_FRAMES) motor.setTargetDelayFrames(framesOfMs(fx::delay::TIME_AT_KNOB_MIN_MS));
        trace.push_back(advance(motor));
        trace.push_back(motor.speed());
    }
    return trace;
}

void testAZeroDeviationGivesExactlyThePositionsOfThePlainMotorThroughAGlide() {
    const auto plain = glideOf([](TapeMotor& motor) { return motor.advance(); });
    const auto zero = glideOf([](TapeMotor& motor) { return motor.advance(0.0f); });
    TEST_ASSERT_TRUE_MESSAGE(plain == zero, "advance(0) differs from advance()");
}

// The step between consecutive positions against (speed + e speed) / 2^32 in double, the speed read after each frame.
void assertStepsFollowTheDeviation(float deviation, size_t fromFrames, size_t toFrames) {
    TapeMotor motor(BEFORE_THE_FIRST_TARGET_FRAMES);
    motor.setTargetDelayFrames(fromFrames);
    uint32_t before = motor.advance(deviation);
    motor.setTargetDelayFrames(toFrames);
    for (size_t n = 1; n < DEVIATION_FRAMES; ++n) {
        const uint32_t now = motor.advance(deviation);
        const double speed = asDouble(motor.speed());
        const double expected = (speed + static_cast<double>(deviation) * speed) / FRACTION_UNITS;
        const double step = static_cast<double>(static_cast<uint32_t>(now - before));
        if (std::fabs(step - expected) > STEP_TOLERANCE_UNITS) failAtFrame("the step", n, step, expected);
        before = now;
    }
}

void testWithAConstantDeviationTheTapeMovesByTheSpeedPlusThatShare() {
    const size_t shortest = framesOfMs(fx::delay::TIME_AT_KNOB_MIN_MS);
    const size_t longest = framesOfMs(fx::delay::TIME_AT_KNOB_MAX_MS);
    for (float deviation : DEVIATIONS_CHECKED) {
        assertStepsFollowTheDeviation(deviation, shortest, shortest);
        assertStepsFollowTheDeviation(deviation, longest, longest);
        assertStepsFollowTheDeviation(deviation, longest, shortest);
    }
}

std::vector<uint32_t> positionsAt(float deviation) {
    TapeMotor motor(BEFORE_THE_FIRST_TARGET_FRAMES);
    motor.setTargetDelayFrames(framesOfMs(fx::delay::TIME_AT_KNOB_MIN_MS));
    std::vector<uint32_t> positions;
    for (size_t n = 0; n < DEVIATION_FRAMES; ++n) positions.push_back(motor.advance(deviation));
    return positions;
}

void testANanDeviationCountsAsZero() {
    TEST_ASSERT_TRUE(positionsAt(std::numeric_limits<float>::quiet_NaN()) == positionsAt(0.0f));
}

void testADeviationBeyondTheMaximumCountsAsTheMaximum() {
    const float infinity = std::numeric_limits<float>::infinity();
    TEST_ASSERT_TRUE_MESSAGE(positionsAt(MAX_DEPTH) != positionsAt(0.0f), "the maximum deviation did nothing");
    TEST_ASSERT_TRUE(positionsAt(FAR_BEYOND_THE_MAXIMUM) == positionsAt(MAX_DEPTH));
    TEST_ASSERT_TRUE(positionsAt(infinity) == positionsAt(MAX_DEPTH));
    TEST_ASSERT_TRUE(positionsAt(-FAR_BEYOND_THE_MAXIMUM) == positionsAt(-MAX_DEPTH));
    TEST_ASSERT_TRUE(positionsAt(-infinity) == positionsAt(-MAX_DEPTH));
}

// Positions wrap around 2^32: "forward" is a difference (uint32_t subtraction) above 0 and below half the wrap.
void assertPositionsStrictlyIncrease(size_t delayFrames) {
    TapeMotor motor(delayFrames);
    fx::dsp::XorshiftNoise noise(DEVIATION_SEED);
    uint32_t before = motor.advance(-MAX_DEPTH);
    for (size_t n = 1; n < DEVIATION_FRAMES; ++n) {
        const float deviation = n % RANDOM_EVERY_FRAMES == 0 ? MAX_DEPTH * noise.next()
                                : n % FASTEST_EVERY_FRAMES == 0 ? MAX_DEPTH
                                                                : -MAX_DEPTH;
        const uint32_t now = motor.advance(deviation);
        const uint32_t step = now - before;
        if (step == 0 || step >= (uint32_t{1} << 31)) failAtFrame("the tape did not move forward", n, step, 0.0);
        before = now;
    }
}

void testWithAnyDeviationWithinTheMaximumThePositionsStrictlyIncrease() {
    assertPositionsStrictlyIncrease(ONE_FRAME_DELAY);
    assertPositionsStrictlyIncrease(framesOfMs(fx::delay::TIME_AT_KNOB_MIN_MS));
    assertPositionsStrictlyIncrease(framesOfMs(fx::delay::TIME_AT_KNOB_MAX_MS));
}

// ---- T9c criterion 9a: the delay memory has room for the slowest tape at the longest TIME.

constexpr size_t HEADROOM_SECONDS = 60;

// The memory the brief gives the delay (DELAY_MEMORY_FRAMES, checked against this formula at level 2): the longest
// delay on the slowest tape, ceil(D / (1 - TAPE_WOBBLE_MAX_DEPTH)) + 1, the older taps of whichever interpolator reads
// further back (T10), and what a line needs to read that back. In double, from the pieces of this level.
size_t delayMemoryFrames() {
    const size_t longest = framesOfMs(std::max(fx::delay::TIME_AT_KNOB_MIN_MS, fx::delay::TIME_AT_KNOB_MAX_MS));
    return fx::dsp::DelayLine::framesToHold(fx::test::wobblingDelayFrames(longest, static_cast<double>(MAX_DEPTH)) +
                                            std::max(fx::dsp::LinearInterpolator::OLDER_TAPS,
                                                     fx::dsp::HermiteInterpolator::OLDER_TAPS));
}

// The worst case of any wobble: the tape at the longest TIME, held TAPE_WOBBLE_MAX_DEPTH slower for good, so the
// tape between the heads spans the most frames it ever can. The positions and the head have the delay's memory.
void testAtTheLongestTimeTheSlowestTapeAlwaysHasTapeUnderTheReadHead() {
    const size_t frames = delayMemoryFrames();
    std::vector<uint32_t> memory(frames);
    fx::dsp::TapePositions positions(memory.data(), frames);
    fx::dsp::TapeReadHead head;
    TapeMotor motor(framesOfMs(fx::delay::TIME_AT_KNOB_MAX_MS));
    motor.setTargetDelayFrames(framesOfMs(fx::delay::TIME_AT_KNOB_MAX_MS));
    bool started = false;
    for (size_t n = 0; n < HEADROOM_SECONDS * static_cast<size_t>(fx::audio::SAMPLE_RATE_HZ); ++n) {
        const uint32_t now = motor.advance(-MAX_DEPTH);
        const bool reads = head.follow(now, positions).has_value();
        if (started && !reads) failAtFrame("no tape under the read head", n, 0.0, static_cast<double>(frames));
        started = started || reads;
        positions.write(now);
    }
    TEST_ASSERT_TRUE_MESSAGE(started, "the read head never started");
}
}  // namespace

void runTapeMotorTests() {
    RUN_TEST(testBeforeAnyTargetTheMotorRunsAtTheSpeedOfItsStartingDelay);
    RUN_TEST(testTheFirstTargetIsTakenAtOnce);
    RUN_TEST(testInOneFrameTheSpeedMovesAtMostTheOnePoleShareOfItsDistance);
    RUN_TEST(testANewTargetMidGlideStartsFromTheSpeedOfTheMomentAndReachesTheNewSpeed);
    RUN_TEST(testAZeroDeviationGivesExactlyThePositionsOfThePlainMotorThroughAGlide);
    RUN_TEST(testWithAConstantDeviationTheTapeMovesByTheSpeedPlusThatShare);
    RUN_TEST(testANanDeviationCountsAsZero);
    RUN_TEST(testADeviationBeyondTheMaximumCountsAsTheMaximum);
    RUN_TEST(testWithAnyDeviationWithinTheMaximumThePositionsStrictlyIncrease);
    RUN_TEST(testAtTheLongestTimeTheSlowestTapeAlwaysHasTapeUnderTheReadHead);
}
