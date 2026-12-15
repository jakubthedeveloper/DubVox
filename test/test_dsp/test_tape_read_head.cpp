#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <optional>
#include <vector>

#include "audio_signal.h"
#include "dsp/delay_line.h"
#include "dsp/read_point.h"
#include "dsp/smoother.h"
#include "dsp/tape.h"
#include "dsp/tape_motor.h"
#include "dsp/tape_positions.h"
#include "dsp/tape_read_head.h"
#include "fx_config.h"
#include "tail_bounds.h"

using fx::dsp::ReadPoint;
using fx::dsp::TapeMotor;
using fx::dsp::TapePositions;
using fx::dsp::TapeReadHead;

namespace {
constexpr double MS_PER_SECOND = 1000.0;
constexpr double WITHIN_ONE_PERCENT = 0.01;
constexpr size_t BEFORE_THE_FIRST_TARGET_FRAMES = 1;
// The first time is taken at once; a test then checks this many delays of frames.
constexpr size_t SETTLED_DELAYS_CHECKED = 2;
// The delays of the T4, T5 and T9a tests that compare repeats sample for sample, mirrored here in frames: 1 ms, TIME
// 0.25 (117.017 ms) and 1 s. Their TIME ends (50 ms and 1.5 s) come from the configuration, in the test.
constexpr size_t EARLIER_TEST_DELAYS[] = {44, 5160, 44100};
constexpr size_t SHORTEST_DELAYS[] = {1, 2, 3};
// Spread values on an exponential grid from 1 frame to the longest TIME.
constexpr size_t SPREAD_DELAYS = 300;
// A delay change at a block start, after the first delay has run this many frames beyond one delay.
constexpr size_t BLOCK = fx::audio::BLOCK_FRAMES;
// A small jump: a delay ratio of about 1.2.
constexpr double SMALL_JUMP_RATIO = 1.2;
// The model takes the glide's per-frame coefficient from the implementation (glideKeep, below) and nothing else. In the
// fastest glide between the TIME ends the head and the model then agree within 0.025 frame (measured): the rounding of
// the motor's float share recursion (2^-24 a frame) and of its whole-unit positions. A fraction taken from the wrong
// side of the bracket, or one frame off, is off by up to a whole frame.
constexpr double MODEL_TOLERANCE_FRAMES = 0.05;
// The fraction is a float (excess / span): consecutive delays may go back by its rounding, about 2^-24.
constexpr double FRACTION_ROUNDING_FRAMES = 1e-6;
// The positions are whole tape units (the integer part of the motor's 32.32 position), so the read point may move by
// one unit of each of its two positions, 2 / speed = 2 D / L frames, either way (1.2e-4 frame at 1.5 s).
constexpr double POSITION_UNITS_OF_JITTER = 2.0;
// The model adds up a million speeds in double at most: its tape is exact to far better than this share of L.
constexpr double MODEL_ROUNDING = 1e-9;

size_t framesOfMs(float ms) {
    return static_cast<size_t>(std::lround(static_cast<double>(ms) * fx::test::SAMPLE_RATE_HZ_DOUBLE / MS_PER_SECOND));
}
size_t shortestTime() {
    return std::min(framesOfMs(fx::delay::TIME_AT_KNOB_MIN_MS), framesOfMs(fx::delay::TIME_AT_KNOB_MAX_MS));
}
size_t longestTime() {
    return std::max(framesOfMs(fx::delay::TIME_AT_KNOB_MIN_MS), framesOfMs(fx::delay::TIME_AT_KNOB_MAX_MS));
}

__attribute__((format(printf, 1, 2))) void failWith(const char* format, ...) {
    char message[200];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(message, sizeof message, format, arguments);
    va_end(arguments);
    TEST_FAIL_MESSAGE(message);
}

// The motor, the positions and the head, played frame by frame as the delay plays them: the frame's position, the
// read before the write, then the position written.
struct Tape {
    explicit Tape(size_t ringFrames) : memory(ringFrames), positions(memory.data(), memory.size()) {}
    std::optional<ReadPoint> next() {
        const uint32_t now = motor.advance();
        const std::optional<ReadPoint> point = head.follow(now, positions);
        positions.write(now);
        return point;
    }
    std::vector<uint32_t> memory;
    TapePositions positions;
    TapeMotor motor{BEFORE_THE_FIRST_TARGET_FRAMES};
    TapeReadHead head;
};

// The ring a delay line needs for the delay: the same frame count as the line's.
size_t ringFor(size_t delayFrames) { return fx::dsp::DelayLine::framesToHold(delayFrames); }

double delayOf(const ReadPoint& point) {
    return static_cast<double>(point.framesBack) - static_cast<double>(point.fraction);
}

void assertExactAt(const std::optional<ReadPoint>& point, size_t delayFrames, size_t frame) {
    if (!point) failWith("D %zu: no read at frame %zu", delayFrames, frame);
    if (point->framesBack != delayFrames || !(point->fraction == 0.0f))
        failWith("D %zu: frame %zu reads %zu frames back, fraction %.9g", delayFrames, frame, point->framesBack,
                 static_cast<double>(point->fraction));
}

// A new tape takes its first delay at once: nothing until the first frame is a delay old, then whole frames exactly.
void assertSteadyDelayIsExact(size_t delayFrames) {
    Tape tape(ringFor(delayFrames));
    tape.motor.setTargetDelayFrames(delayFrames);
    for (size_t n = 0; n < delayFrames; ++n) {
        if (tape.next()) failWith("D %zu: a read at frame %zu, before the first frame is a delay old", delayFrames, n);
    }
    for (size_t n = delayFrames; n < (1 + SETTLED_DELAYS_CHECKED) * delayFrames + 1; ++n)
        assertExactAt(tape.next(), delayFrames, n);
}

void testASteadyDelayReadsWholeFramesForTheShortestDelays() {
    for (size_t delay : SHORTEST_DELAYS) assertSteadyDelayIsExact(delay);
}

void testASteadyDelayReadsWholeFramesForTheDelaysOfTheEarlierExactTests() {
    for (size_t delay : EARLIER_TEST_DELAYS) assertSteadyDelayIsExact(delay);
    for (float ms : {fx::delay::TIME_AT_KNOB_MIN_MS, fx::delay::TIME_AT_KNOB_MAX_MS})
        assertSteadyDelayIsExact(framesOfMs(ms));
}

void testASteadyDelayReadsWholeFramesForDelaysSpreadOverTheWholeRange() {
    const double ratio = std::pow(static_cast<double>(longestTime()), 1.0 / static_cast<double>(SPREAD_DELAYS - 1));
    size_t previous = 0;
    for (size_t i = 0; i < SPREAD_DELAYS; ++i) {
        const size_t delay = static_cast<size_t>(std::lround(std::pow(ratio, static_cast<double>(i))));
        if (delay != previous) assertSteadyDelayIsExact(delay);
        previous = delay;
    }
}

// ---- The glide against a model in double, independent of the implementation but for the glide's per-frame
// coefficient: its own one-pole recursion on the speed, its own tape added up frame by frame, and its own read point,
// the moment whose tape since equals the tape between the heads, by linear interpolation between frames.

// The one value the model takes from the implementation: the glide's per-frame coefficient, from the Smoother over
// TIME_GLIDE_MS (its own tests prove its time). The same coefficient computed in double from TIME_GLIDE_MS is 6.7e-9
// above the float one, and over the fastest glide that alone moves the read point by up to 0.69 frame (measured): a
// tolerance that wide could not catch a fraction taken from the wrong side.
double glideKeep() {
    fx::dsp::Smoother share;
    share.setTimeMs(fx::delay::TIME_GLIDE_MS);
    share.reset(1.0f);
    share.setTarget(0.0f);
    return static_cast<double>(share.next());
}

// The tape in double, L = 1: speed 1 / D, the glide a one-pole from the speed of the moment.
struct ModelTape {
    std::vector<double> positions;
    double speed = 0.0;
    double target = 0.0;
    double share = 0.0;
    double from = 0.0;
    size_t older = 0;

    void setDelay(size_t frames) {
        from = speed;
        target = 1.0 / static_cast<double>(frames);
        share = positions.empty() ? 0.0 : 1.0;
    }
    // Advances one frame; gives the delay in frames once the tape since frame 0 is at least L.
    std::optional<double> next(double keep) {
        share *= keep;
        speed = target + share * (from - target);
        positions.push_back((positions.empty() ? 0.0 : positions.back()) + speed);
        const size_t now = positions.size() - 1;
        if (positions[now] - positions[0] < 1.0 - MODEL_ROUNDING) return std::nullopt;
        while (positions[now] - positions[older + 1] >= 1.0 - MODEL_ROUNDING) ++older;
        const double fraction = (positions[now] - 1.0 - positions[older]) / (positions[older + 1] - positions[older]);
        return static_cast<double>(now - older) - fraction;
    }
};

struct GlideRun {
    size_t from;
    size_t to;
    size_t jumpFrame;
    size_t frames;
};

// The glide share flushes to exact 0 by then (tail_bounds, from 1 at the one-pole's fall per frame), and one delay
// later every frame around the read point was recorded at the exact target speed.
size_t exactAgainAfterJump(size_t toFrames) {
    const double frames =
        static_cast<double>(fx::delay::TIME_GLIDE_MS) * fx::test::SAMPLE_RATE_HZ_DOUBLE / MS_PER_SECOND;
    const double fall = std::exp(std::log(WITHIN_ONE_PERCENT) / frames);
    return fx::test::withTailMargin(fx::test::framesToFallBelow(1.0, fall, 1)) + toFrames;
}

GlideRun glideRun(size_t from, size_t to) {
    const size_t jump = (from + BLOCK) / BLOCK * BLOCK;
    return {from, to, jump, jump + exactAgainAfterJump(to) + SETTLED_DELAYS_CHECKED * to + 1};
}

void assertGlideFollowsTheModel(const GlideRun& run) {
    const double keep = glideKeep();
    Tape tape(ringFor(std::max(run.from, run.to)));
    ModelTape model;
    tape.motor.setTargetDelayFrames(run.from);
    model.setDelay(run.from);
    const double jitter = POSITION_UNITS_OF_JITTER * static_cast<double>(std::max(run.from, run.to)) /
                              static_cast<double>(fx::dsp::TAPE_BETWEEN_HEADS) +
                          FRACTION_ROUNDING_FRAMES;
    const double low = static_cast<double>(std::min(run.from, run.to)) - jitter;
    const double high = static_cast<double>(std::max(run.from, run.to)) + jitter;
    const double direction = run.to > run.from ? 1.0 : -1.0;
    double previous = static_cast<double>(run.from);
    for (size_t n = 0; n < run.frames; ++n) {
        if (n == run.jumpFrame) {
            tape.motor.setTargetDelayFrames(run.to);
            model.setDelay(run.to);
        }
        const std::optional<ReadPoint> point = tape.next();
        const std::optional<double> expected = model.next(keep);
        if (n < run.from) continue;
        if (!point || !expected) failWith("%zu -> %zu: no read at frame %zu", run.from, run.to, n);
        const double delay = delayOf(*point);
        if (std::fabs(delay - *expected) > MODEL_TOLERANCE_FRAMES)
            failWith("%zu -> %zu: frame %zu reads %.4f frames back, the model %.4f", run.from, run.to, n, delay,
                     *expected);
        if (delay < low || delay > high)
            failWith("%zu -> %zu: frame %zu reads %.4f frames back, outside the two delays", run.from, run.to, n,
                     delay);
        if ((delay - previous) * direction < -jitter)
            failWith("%zu -> %zu: frame %zu turned back from %.6f to %.6f", run.from, run.to, n, previous, delay);
        previous = delay;
        if (n >= run.jumpFrame + exactAgainAfterJump(run.to)) assertExactAt(point, run.to, n);
    }
}

void testAGlideToTheLongestTimeFollowsTheTape() { assertGlideFollowsTheModel(glideRun(shortestTime(), longestTime())); }

void testAGlideToTheShortestTimeFollowsTheTape() {
    assertGlideFollowsTheModel(glideRun(longestTime(), shortestTime()));
}

void testASmallJumpGlidesAlongTheTapeBothWays() {
    const size_t from = framesOfMs(fx::delay::TIME_AT_KNOB_MIN_MS) * 2;
    const size_t to = static_cast<size_t>(std::lround(static_cast<double>(from) * SMALL_JUMP_RATIO));
    assertGlideFollowsTheModel(glideRun(from, to));
    assertGlideFollowsTheModel(glideRun(to, from));
}

// ---- The search: during the fastest glide (to the shortest time from the longest), no frame steps the head more than
// the ratio of the two delays, rounded up, and one.
void testTheHeadStepsAtMostTheDelayRatioPlusOneFramesInAFrame() {
    const GlideRun run = glideRun(longestTime(), shortestTime());
    const size_t limit = (run.from + run.to - 1) / run.to + 1;
    Tape tape(ringFor(run.from));
    tape.motor.setTargetDelayFrames(run.from);
    std::optional<size_t> previous;
    size_t most = 0;
    for (size_t n = 0; n < run.frames; ++n) {
        if (n == run.jumpFrame) tape.motor.setTargetDelayFrames(run.to);
        const std::optional<ReadPoint> point = tape.next();
        if (!point) continue;
        if (previous) {
            // One frame later the head's frame is one frame further back; every step forward takes one off.
            const size_t steps = *previous + 1 - point->framesBack;
            most = std::max(most, steps);
            if (steps > limit) failWith("frame %zu: the head stepped %zu frames, limit %zu", n, steps, limit);
        }
        previous = point->framesBack;
    }
    TEST_ASSERT_TRUE_MESSAGE(most > 1, "the head never had to catch up");
}
}  // namespace

void runTapeReadHeadTests() {
    RUN_TEST(testASteadyDelayReadsWholeFramesForTheShortestDelays);
    RUN_TEST(testASteadyDelayReadsWholeFramesForTheDelaysOfTheEarlierExactTests);
    RUN_TEST(testASteadyDelayReadsWholeFramesForDelaysSpreadOverTheWholeRange);
    RUN_TEST(testAGlideToTheLongestTimeFollowsTheTape);
    RUN_TEST(testAGlideToTheShortestTimeFollowsTheTape);
    RUN_TEST(testASmallJumpGlidesAlongTheTapeBothWays);
    RUN_TEST(testTheHeadStepsAtMostTheDelayRatioPlusOneFramesInAFrame);
}
