// The delay as the musician meets it on the panel, through the whole box (stage 3, outside-in).
// A test marked FX_PENDING_UNTIL names the task that makes it pass; see tasks/README.md.
#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <optional>

#include "analyzers.h"
#include "audio_signal.h"
#include "click_detector.h"
#include "fx_config.h"
#include "generators.h"
#include "panel/panel_state.h"
#include "panel/panel_voicing.h"
#include "pending.h"
#include "render_target.h"
#include "tail_bounds.h"
#include "targets.h"

using fx::delay::CHAOS_FEEDBACK_MAX;
using fx::delay::PEDAL_MIN;
using fx::delay::SONG_FEEDBACK_MAX;
using fx::panel::DelayMode;
using fx::panel::PanelState;
using fx::test::PanelForFrame;
using fx::test::Signal;

namespace {
// ---- What the tests agree on, with the reason for each number.

constexpr size_t BLOCK = fx::audio::BLOCK_FRAMES;
constexpr float KNEE = fx::output::OUTPUT_SOFT_CLIP_KNEE;

// The ends of the knobs, and a full-scale knob setting.
constexpr float KNOB_MIN = 0.0f;
constexpr float KNOB_MAX = 1.0f;

// Levels that stay below the output soft clip knee, so a level compared is a level of the delay alone.
constexpr float BURST_LEVEL = 0.25f;
constexpr float TONE_LEVEL = 0.5f;
constexpr float IMPULSE_LEVEL = 0.5f;
static_assert(TONE_LEVEL < KNEE && IMPULSE_LEVEL < KNEE && BURST_LEVEL < KNEE, "test levels stay below the knee");

constexpr float BURST_HZ = 1000.0f;
constexpr float VOICE_TONE_HZ = 220.0f;
constexpr size_t BURST_START = 1000;
constexpr float BURST_FADE_SECONDS = 0.01f;
constexpr float TONE_FADE_IN_SECONDS = 0.1f;
// A tone is in its steady state this long after its fade-in and the delay time, before a test moves a knob.
constexpr float STEADY_TONE_SECONDS = 0.5f;

// The short burst of the SONG and ceiling tests.
constexpr float BURST_SECONDS = 0.2f;
// The longer burst of the level tests, and the silence after its repeat.
constexpr float LEVEL_BURST_SECONDS = 0.3f;
constexpr float LEVEL_AFTER_SECONDS = 0.1f;
// Silence rendered after a repeat, so a second or a late repeat would show up.
constexpr float AFTER_REPEAT_SECONDS = 0.2f;

// TIME_GLIDE_MS, SEND_SMOOTHING_MS and FEEDBACK_SMOOTHING_MS each mean "the time to reach the target within 1 %", so a
// one-pole has tau = T / 4.6. The longest TIME step (66150 frames) is below 0.1 frame after ln(661500) = 13.4 tau,
// which is 2.9 T; these multiples of T are far above that, so they are safe upper bounds under that meaning.
constexpr float SETTLE_TIMES_OF_CONFIGURED_TIME = 10.0f;
// ln(1 / EXACT_ZERO_BELOW) is 34.5 tau = 7.5 T: a one-pole smoothing flushes to an exact zero by then.
constexpr float TIMES_OF_CONFIGURED_TIME_TO_EXACT_ZERO = 40.0f;
// After a TIME glide the delay also has to move through the line: this many longest delays on top of the glide.
constexpr size_t LONGEST_DELAYS_AFTER_GLIDE = 2;

// Relative error allowed on a level that is only scaled by a gain (the same signal, the same windows).
constexpr double LEVEL_RATIO_TOLERANCE = 0.02;
// The most the level ratio across a SEND or pedal move may differ from the one the new send gives (relative, with a
// floor of 1 so an expected ratio of 0 still has room for the noise floor).
constexpr double MOVE_RATIO_TOLERANCE = 0.05;
// One frame, the rounding of the delay time to whole frames.
constexpr size_t ARRIVAL_TOLERANCE_FRAMES = 1;
constexpr float ARRIVAL_THRESHOLD = IMPULSE_LEVEL / 2.0f;
// The send high-pass (first or second order) takes about 2 pi fc / fs of the first impulse sample; twice that is the
// bound for either order. A send smoothed up from 0 would give about 0.002 of it: the test still proves "at once".
constexpr double SEND_HIGHPASS_FIRST_SAMPLE_LOSS =
    2.0 * 2.0 * fx::test::PI * static_cast<double>(fx::delay::SEND_HIGHPASS_HZ) / fx::test::SAMPLE_RATE_HZ_DOUBLE;

// The share the pitch has to move during a glide: about a semitone (5.9 %) is clearly audible.
constexpr float PITCH_SHIFT_MIN_SHARE = 0.05f;
// The pitch after the glide is the original within this share (the zero-crossing estimate over half a second is far
// better).
constexpr float PITCH_SETTLED_TOLERANCE = 0.005f;
constexpr float PITCH_WINDOW_SECONDS = 0.5f;
// During a glide, no 40 ms stretch may be faster than the tape allows (the delay-time ratio, or 1 when lengthening),
// within this share: a correct 100 ms glide reaches 547.2 Hz of a bound of 548.9 Hz.
constexpr float PITCH_BOUND_TOLERANCE = 0.02f;
constexpr float PITCH_BOUND_WINDOW_SECONDS = 0.04f;

// Transient overshoot of the loop filters on a sample peak (+20 dB), kept from T7: the filters only cut, so the passes
// fall in energy by the feedback, and a sample peak can sit above that fall by little (the high-pass impulse response
// sums in magnitude to 2 (1 - G) < 2). The tails measured in T9a end well inside the bound it gives.
constexpr double LOOP_TRANSIENT_ALLOWANCE = 10.0;
// What the loop holds at most when a test switches from CHAOS: the voice stopped long before, so the line holds only
// the clipped feedback, never above the loop clip ceiling.
constexpr double LOOP_PEAK_AT_SWITCH = static_cast<double>(fx::delay::DELAY_LOOP_CLIP_CEILING);
// Silence that must follow the last non-zero sample, for a tail to count as ended in exact zeros.
constexpr float EXACT_ZERO_CHECK_SECONDS = 2.0f;
// The RMS ratio of two passes through the linear loop filters is exact to well under 0.1 %. The loop filters cut about
// 1.9 % at 1 kHz, so a SONG maximum up to about 0.965 would still pass; T8 pins the value through parametersFor.
constexpr double DECAY_RATE_TOLERANCE = 0.005;
constexpr size_t PASSES_BEFORE_DECAY_CHECK = 5;
constexpr size_t PASSES_CHECKED = 20;
constexpr float PASS_WINDOW_PAD_SECONDS = 0.02f;
constexpr float TIME_FOR_PASSES = 0.5f;
// -60 dBFS: a repeat quieter than this is not there.
constexpr float AUDIBLE_RMS = 0.001f;
constexpr float FEEDBACK_BELOW_SHARED_RANGE = 0.5f;
constexpr float SHARED_RANGE_RUN_SECONDS = 1.5f;
constexpr float TO_CHAOS_AT_SECONDS = 0.3f;
constexpr float BACK_TO_SONG_AT_SECONDS = 0.6f;

constexpr float CHAOS_TIME = 0.25f;
constexpr float CHAOS_SECONDS_BEFORE_CHANGE = 8.0f;
constexpr float CHAOS_STEADY_WINDOW_SECONDS = 1.0f;
constexpr float OSCILLATION_WINDOW_SECONDS = 0.01f;
// An oscillation is a SONG loop's leftover at that time times this much (burst RMS * SONG_FEEDBACK_MAX ^ passes), so a
// plain decaying tail never passes for one. Echoes overlapping inside the burst are not counted: the CHAOS burst is
// shorter than two loops.
constexpr double OSCILLATION_OVER_SONG_LEFTOVER = 3.0;
constexpr float CEILING_RUN_SECONDS = 10.0f;
constexpr float NOISE_FULL_SCALE = 1.0f;
constexpr uint32_t NOISE_SEED = 23;
// The worst click ratio around a feedback change may be this many times the worst ratio of the steady oscillation:
// a smoothed change adds little roughness, a step adds tens.
constexpr float SWITCH_CLICK_ALLOWANCE = 2.0f;
// Measured in T9a (CHAOS at FEEDBACK 1, TIME 0.25, at the four phases): the steady worst ratio is 0.067, so 2 * steady
// (0.135) binds. A correct, smoothed change measures 0.067 around it (1.0 times steady); FEEDBACK turned to 0 in one
// block with the smoothing removed measures 0.421-0.429 (6.3 times steady).
// The floor is far below the steady ratio and every unsmoothed change: it only guards against a near-pure oscillation,
// whose steady ratio near 0 would reject any change.
constexpr float CHAOS_CLICK_FLOOR = 0.01f;
constexpr float CLICK_LEAD_SECONDS = 0.1f;
constexpr float SWITCH_WATCH_SECONDS = 4.0f;
constexpr size_t CHANGE_PHASES_PER_LOOP = 4;

// A repeat of the 20 Hz sine (a quarter of SEND_HIGHPASS_HZ) is at least this far below the repeat at 1 kHz.
constexpr float LOW_END_CUT_MIN_DB = 9.0f;
constexpr float LOW_END_MEASURE_SECONDS = 2.0f;
constexpr float LOW_END_QUARTER = 0.25f;

// ---- Failing with a number in the message.

__attribute__((format(printf, 1, 2))) void failWith(const char* format, ...) {
    char message[200];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(message, sizeof message, format, arguments);
    va_end(arguments);
    TEST_FAIL_MESSAGE(message);
}

void assertRatioWithin(const char* what, double expected, double actual, double tolerance) {
    if (std::fabs(actual - expected) <= tolerance * std::fabs(expected)) return;
    failWith("%s: expected %.4f (within %.1f %%), got %.4f", what, expected, tolerance * 100.0, actual);
}

double asDouble(float value) { return static_cast<double>(value); }

// ---- The panel.

PanelState delayOnly(float send, float time) {
    PanelState panel;
    panel.send = send;
    panel.time = time;
    panel.level = KNOB_MAX;
    return panel;  // FEEDBACK, TONE and SPACE at 0: the delay alone, its repeats at unity
}

PanelState withFeedback(PanelState panel, float feedback, DelayMode mode = DelayMode::Song) {
    panel.feedback = feedback;
    panel.mode = mode;
    return panel;
}

PanelState withPedal(PanelState panel, float pedal) {
    panel.pedal = pedal;
    return panel;
}

// ---- Time in frames.

size_t framesOf(float seconds) { return fx::test::framesFor(seconds); }
size_t framesOfMs(float ms) { return framesOf(ms / 1000.0f); }
double secondsOf(size_t frames) { return static_cast<double>(frames) / fx::test::SAMPLE_RATE_HZ_DOUBLE; }

// What the panel means as a delay time, from the core's own mapping, so the tests survive a new TIME curve.
float delayMsAt(float time) { return fx::panel::parametersFor(delayOnly(KNOB_MAX, time)).delayMs; }
size_t delayFramesAt(float time) { return framesOfMs(delayMsAt(time)); }
size_t longestDelayFrames() { return std::max(delayFramesAt(KNOB_MIN), delayFramesAt(KNOB_MAX)); }

// A panel change takes effect at a block start; a test names that frame.
size_t blockAligned(size_t frame) { return (frame + BLOCK - 1) / BLOCK * BLOCK; }

// The stretch that holds a whole TIME glide, and the time after a TIME change when the repeats are settled.
size_t glideFrames() { return framesOfMs(fx::delay::TIME_GLIDE_MS * SETTLE_TIMES_OF_CONFIGURED_TIME); }
size_t timeSettledFrames() { return glideFrames() + LONGEST_DELAYS_AFTER_GLIDE * longestDelayFrames(); }

// ---- Signals.

Signal burstAt(float hz, size_t frames, size_t burstFrames) {
    return fx::test::sineBurst(frames, hz, BURST_LEVEL, BURST_START, burstFrames, framesOf(BURST_FADE_SECONDS));
}

Signal shortBurst(size_t frames) { return burstAt(BURST_HZ, frames, framesOf(BURST_SECONDS)); }
Signal levelBurst(size_t frames) { return burstAt(BURST_HZ, frames, framesOf(LEVEL_BURST_SECONDS)); }

// A sine from frame 0 with a soft start, running to the end: its repeats have no edge to be mistaken for a click.
Signal steadyTone(size_t frames, float hz, float level) {
    const size_t fade = framesOf(TONE_FADE_IN_SECONDS);
    return fx::test::sineBurst(frames, hz, level, 0, frames + fade, fade);
}

// ---- Playing through a new box.

Signal play(const Signal& input, const PanelForFrame& panelAt) {
    fx::test::BoxTarget box{fx::effects::TapeCharacter::none()};
    return fx::test::processInBlocks(box, input, panelAt);
}

Signal play(const Signal& input, const PanelState& panel) {
    return play(input, [panel](size_t) { return panel; });
}

// For runs of many minutes of audio: the output is not kept, only its first frames, its last non-zero sample and
// whether a NaN or Inf came out. The run stops early, at the end of a chunk, once it is past `mayStopFrom` and the
// output has been exact zeros for EXACT_ZERO_CHECK_SECONDS.
// A whole number of blocks per chunk, so the result is bit for bit that of one long run.
constexpr size_t STREAM_CHUNK_FRAMES = BLOCK * 512;

struct StreamPlan {
    size_t headFrames;
    size_t mayStopFrom;
    size_t totalFrames;
    // The longest gap between passes. The quiet stretch that ends a run is this much longer than
    // EXACT_ZERO_CHECK_SECONDS, so the gap between two passes can never fill it.
    size_t passFrames;
};

struct StreamedRun {
    Signal head;
    std::optional<size_t> lastNonZero;  // a NaN counts as non-zero
    bool sawNanOrInf = false;
};

bool isQuietLongEnough(const StreamedRun& run, size_t framesDone, const StreamPlan& plan) {
    if (framesDone < plan.mayStopFrom) return false;
    const size_t quietSince = run.lastNonZero ? *run.lastNonZero + 1 : 0;
    return framesDone - quietSince >= framesOf(EXACT_ZERO_CHECK_SECONDS) + plan.passFrames;
}

void takeChunk(StreamedRun& run, const Signal& chunk, size_t start, const StreamPlan& plan) {
    for (size_t n = 0; n < chunk.size(); ++n) {
        const size_t frame = start + n;
        if (frame < plan.headFrames) run.head.push_back(chunk[n]);
        if (!std::isfinite(chunk[n])) run.sawNanOrInf = true;
        if (!(chunk[n] == 0.0f)) run.lastNonZero = frame;
    }
}

StreamedRun streamThroughNewBox(const Signal& input, const PanelForFrame& panelAt, const StreamPlan& plan) {
    fx::test::BoxTarget box{fx::effects::TapeCharacter::none()};
    StreamedRun run;
    run.head.reserve(plan.headFrames);
    for (size_t start = 0; start < plan.totalFrames; start += STREAM_CHUNK_FRAMES) {
        const size_t frames = std::min(STREAM_CHUNK_FRAMES, plan.totalFrames - start);
        Signal chunkIn = fx::test::slice(input, start, frames);
        chunkIn.resize(frames, 0.0f);
        Signal chunkOut(frames, 0.0f);
        fx::test::processInBlocks(box, chunkIn.data(), chunkOut.data(), frames,
                                  [&](size_t inChunk) { return panelAt(start + inChunk); });
        takeChunk(run, chunkOut, start, plan);
        if (isQuietLongEnough(run, start + frames, plan)) break;
    }
    return run;
}

void assertEndedInExactZerosBefore(const StreamedRun& run, size_t zeroFrom) {
    if (!run.lastNonZero || *run.lastNonZero < zeroFrom) return;
    failWith("not exact zeros from frame %zu: a non-zero sample at frame %zu (%.2f s late)", zeroFrom,
             *run.lastNonZero, secondsOf(*run.lastNonZero - zeroFrom));
}

// ---- Measuring.

bool allExactZeros(const Signal& signal) {
    return std::all_of(signal.begin(), signal.end(), [](float sample) { return sample == 0.0f; });
}

float rmsOver(const Signal& signal, size_t from, size_t frames) {
    return fx::test::rms(fx::test::slice(signal, from, frames));
}

// The quietest stretch of `windowFrames` frames in the signal.
float quietestRms(const Signal& signal, size_t windowFrames) {
    float quietest = std::numeric_limits<float>::max();
    for (size_t from = 0; from + windowFrames <= signal.size(); from += windowFrames)
        quietest = std::min(quietest, rmsOver(signal, from, windowFrames));
    return quietest;
}

// The frames of a run that plays a level burst, through its repeat and a little silence.
size_t levelRunFrames(size_t delay) {
    return BURST_START + delay + framesOf(LEVEL_BURST_SECONDS) + framesOf(LEVEL_AFTER_SECONDS);
}

// The level of the settled repeat of a 1 kHz burst, at TIME 0 and the given panel.
float repeatLevelOf(const PanelState& panel) {
    const size_t burstFrames = framesOf(LEVEL_BURST_SECONDS);
    const size_t fade = framesOf(BURST_FADE_SECONDS);
    const size_t delay = delayFramesAt(panel.time);
    const Signal output = play(levelBurst(levelRunFrames(delay)), panel);
    const Signal repeat = fx::test::slice(output, BURST_START + delay + fade, burstFrames - 2 * fade);
    return fx::test::amplitudeAt(repeat, BURST_HZ);
}

// The delay-time ratio a TIME move can raise the pitch by (the tape runs faster by it), 1 when TIME is lengthened.
float tapeRatioBound(float timeFrom, float timeTo) { return std::max(1.0f, delayMsAt(timeFrom) / delayMsAt(timeTo)); }

float clickBoundFor(float toneHz, float timeFrom, float timeTo) {
    return toneHz * tapeRatioBound(timeFrom, timeTo) * fx::test::CLICK_FMAX_PER_TONE;
}

void assertNoClick(const Signal& signal, float highestHz) {
    const fx::test::ClickReport report = fx::test::detectClicks(signal, highestHz);
    if (!report.found) return;
    failWith("click at frame %zu (%.3f s), worst ratio %.2f", report.firstFrame, secondsOf(report.firstFrame),
             asDouble(report.worstRatio));
}

// No 40 ms stretch from `fromFrame` for `frames` frames has a pitch above what the tape allows.
void assertPitchWithinTheTape(const Signal& output, size_t fromFrame, size_t frames, float timeFrom, float timeTo) {
    const float limit = VOICE_TONE_HZ * tapeRatioBound(timeFrom, timeTo) * (1.0f + PITCH_BOUND_TOLERANCE);
    const size_t window = framesOf(PITCH_BOUND_WINDOW_SECONDS);
    for (size_t start = fromFrame; start + window <= fromFrame + frames; start += window) {
        const std::optional<float> pitch = fx::test::pitchHz(fx::test::slice(output, start, window));
        if (pitch && *pitch > limit)
            failWith("pitch %.1f Hz at %.3f s is above the tape's %.1f Hz", asDouble(*pitch), secondsOf(start),
                     asDouble(limit));
    }
}

// ================= The pedal and SEND (criteria 1 to 3) =================

constexpr float SEND_LOW = 0.3f;
constexpr float SEND_HIGH = 0.6f;
constexpr float SEND_FOR_PEDAL = 0.8f;
constexpr float PEDAL_HALF = 0.5f;
constexpr float TIME_HALF = 0.5f;

void testRepeatLevelIsProportionalToSendWithThePedalUnplugged() {
    const float low = repeatLevelOf(delayOnly(SEND_LOW, KNOB_MIN));
    const float high = repeatLevelOf(delayOnly(SEND_HIGH, KNOB_MIN));
    assertRatioWithin("level at SEND 0.6 over level at SEND 0.3", 2.0, asDouble(high / low), LEVEL_RATIO_TOLERANCE);
}

Signal levelBurstThrough(const PanelState& panel) {
    return play(levelBurst(levelRunFrames(delayFramesAt(panel.time))), panel);
}

void testSendAtZeroGivesExactZeros() {
    const Signal output = levelBurstThrough(delayOnly(KNOB_MIN, KNOB_MIN));
    TEST_ASSERT_TRUE_MESSAGE(allExactZeros(output), "SEND 0 must give an output of exact zeros");
}

void testPedalAtZeroGivesTheSendOfPedalMin() {
    const PanelState panel = delayOnly(SEND_FOR_PEDAL, KNOB_MIN);
    if constexpr (PEDAL_MIN == 0.0f) {
        TEST_ASSERT_TRUE_MESSAGE(allExactZeros(levelBurstThrough(withPedal(panel, KNOB_MIN))),
                                 "pedal at 0 with PEDAL_MIN 0 must give exact zeros");
    } else {
        const double unplugged = asDouble(repeatLevelOf(panel));
        assertRatioWithin("level with the pedal at 0", unplugged * asDouble(PEDAL_MIN / SEND_FOR_PEDAL),
                          asDouble(repeatLevelOf(withPedal(panel, KNOB_MIN))), LEVEL_RATIO_TOLERANCE);
    }
}

void testPedalInBetweenFollowsTheFormula() {
    const PanelState panel = delayOnly(SEND_FOR_PEDAL, KNOB_MIN);
    const double expectedShare = asDouble((PEDAL_MIN + PEDAL_HALF * (SEND_FOR_PEDAL - PEDAL_MIN)) / SEND_FOR_PEDAL);
    const double unplugged = asDouble(repeatLevelOf(panel));
    assertRatioWithin("level with the pedal half down", unplugged * expectedShare,
                      asDouble(repeatLevelOf(withPedal(panel, PEDAL_HALF))), LEVEL_RATIO_TOLERANCE);
}

// ================= TIME (criteria 4 and 4a) =================

void assertFirstRepeatArrivesAfter(float time, float expectedMs) {
    // The box starts at the other end of the knob and is turned at the second block: only the glide is under test.
    const float otherEnd = time < TIME_HALF ? KNOB_MAX : KNOB_MIN;
    const size_t impulseFrame = blockAligned(timeSettledFrames());
    const size_t expectedFrame = impulseFrame + framesOfMs(expectedMs);
    const size_t frames = expectedFrame + framesOf(AFTER_REPEAT_SECONDS);
    const Signal output = play(fx::test::impulse(frames, impulseFrame, IMPULSE_LEVEL),
                               [&](size_t start) { return delayOnly(KNOB_MAX, start < BLOCK ? otherEnd : time); });

    const std::optional<size_t> arrival = fx::test::firstArrival(output, ARRIVAL_THRESHOLD);
    if (!arrival) failWith("no repeat arrived; expected frame %zu", expectedFrame);
    const size_t difference = *arrival > expectedFrame ? *arrival - expectedFrame : expectedFrame - *arrival;
    if (difference > ARRIVAL_TOLERANCE_FRAMES)
        failWith("first repeat at frame %zu, expected %zu (+-%zu)", *arrival, expectedFrame, ARRIVAL_TOLERANCE_FRAMES);
}

void testAfterSettlingAtTimeZeroTheFirstRepeatComesAfterTheShortestTime() {
    assertFirstRepeatArrivesAfter(KNOB_MIN, fx::delay::TIME_AT_KNOB_MIN_MS);
}

void testAfterSettlingAtTimeOneTheFirstRepeatComesAfterTheLongestTime() {
    assertFirstRepeatArrivesAfter(KNOB_MAX, fx::delay::TIME_AT_KNOB_MAX_MS);
}

void testANewBoxTakesItsFirstPanelAtOnce() {
    const size_t delay = framesOfMs(fx::delay::TIME_AT_KNOB_MAX_MS);
    const size_t frames = delay + framesOf(AFTER_REPEAT_SECONDS);
    const Signal output = play(fx::test::impulse(frames, 0, IMPULSE_LEVEL), delayOnly(KNOB_MAX, KNOB_MAX));

    const std::optional<size_t> arrival = fx::test::firstArrival(output, 0.0f);
    if (!arrival) failWith("no repeat arrived; expected frame %zu", delay);
    if (*arrival != delay) failWith("first repeat at frame %zu, expected exactly %zu", *arrival, delay);
    // The send high-pass takes a little of the first sample; a send smoothed up from 0 would take almost all of it.
    const double atMost = asDouble(IMPULSE_LEVEL);
    const double atLeast = atMost * (1.0 - SEND_HIGHPASS_FIRST_SAMPLE_LOSS);
    if (asDouble(output[delay]) > atMost || asDouble(output[delay]) < atLeast)
        failWith("the repeat is %.4f, expected between %.4f and %.4f (SEND at once)", asDouble(output[delay]), atLeast,
                 atMost);
}

// ================= TIME turns without clicks, and like tape (criteria 5 and 6) =================

constexpr float TIME_LOW = 0.3f;
constexpr float TIME_MID = 0.6f;
constexpr float TIME_HIGH = 0.8f;
constexpr float TURN_SECONDS = 0.5f;
constexpr float TAIL_AFTER_TURN_SECONDS = 2.5f;

// TIME at `from` until `moveFrame`, then to `to`, linearly over `turnFrames` (0 frames: in one block).
PanelForFrame timeMove(float from, float to, size_t moveFrame, size_t turnFrames) {
    return [=](size_t start) {
        if (start < moveFrame) return delayOnly(KNOB_MAX, from);
        const size_t into = start - moveFrame;
        if (into >= turnFrames) return delayOnly(KNOB_MAX, to);
        return delayOnly(KNOB_MAX, from + (to - from) * static_cast<float>(into) / static_cast<float>(turnFrames));
    };
}

// A move a steady tone has settled for: after its fade-in and the first repeat.
size_t moveFrameAfterSteadyRepeat(float timeFrom) {
    return blockAligned(framesOf(TONE_FADE_IN_SECONDS + STEADY_TONE_SECONDS) + delayFramesAt(timeFrom));
}

void assertTimeMoveMakesNoClick(float from, float to, size_t turnFrames) {
    const size_t moveFrame = moveFrameAfterSteadyRepeat(from);
    const size_t frames = moveFrame + turnFrames + framesOf(TAIL_AFTER_TURN_SECONDS) + delayFramesAt(to);
    const Signal output =
        play(steadyTone(frames, VOICE_TONE_HZ, TONE_LEVEL), timeMove(from, to, moveFrame, turnFrames));
    assertNoClick(output, clickBoundFor(VOICE_TONE_HZ, from, to));
    assertPitchWithinTheTape(output, moveFrame, turnFrames + glideFrames(), from, to);
}

void testTurningTimeSlowlyUpMakesNoClick() {
    assertTimeMoveMakesNoClick(TIME_LOW, TIME_MID, framesOf(TURN_SECONDS));
}

void testJumpingTimeUpInOneBlockMakesNoClick() {
    assertTimeMoveMakesNoClick(TIME_LOW, TIME_HIGH, 0);
}

void testJumpingTimeDownInOneBlockMakesNoClick() {
    assertTimeMoveMakesNoClick(TIME_HIGH, TIME_LOW, 0);
}

struct TimeMoveRun {
    Signal output;
    size_t moveFrame;
    size_t glideFrames;
    size_t settledFrom;
};

// A steady 220 Hz tone through a TIME jump, long enough for the glide to end and a settled stretch after it.
TimeMoveRun runTimeJump(float from, float to) {
    TimeMoveRun run;
    run.moveFrame = moveFrameAfterSteadyRepeat(from);
    run.glideFrames = glideFrames();
    run.settledFrom = run.moveFrame + timeSettledFrames();
    const size_t frames = run.settledFrom + framesOf(PITCH_WINDOW_SECONDS);
    run.output = play(steadyTone(frames, VOICE_TONE_HZ, TONE_LEVEL), timeMove(from, to, run.moveFrame, 0));
    return run;
}

// Over the whole glide the pitch is the tape's mean speed: (window - change of delay time) / window, whatever the
// shape of the glide.
float pitchDuringTheGlide(const TimeMoveRun& run) {
    return fx::test::pitchHz(fx::test::slice(run.output, run.moveFrame, run.glideFrames)).value_or(0.0f);
}

float pitchAfterTheGlide(const TimeMoveRun& run) {
    const size_t window = framesOf(PITCH_WINDOW_SECONDS);
    return fx::test::pitchHz(fx::test::slice(run.output, run.settledFrom, window)).value_or(0.0f);
}

void testLongerTimeLowersThePitchOfTheRepeatsDuringTheGlide() {
    const TimeMoveRun run = runTimeJump(TIME_LOW, TIME_MID);
    const float pitch = pitchDuringTheGlide(run);
    const float limit = VOICE_TONE_HZ * (1.0f - PITCH_SHIFT_MIN_SHARE);
    if (!(pitch < limit))
        failWith("pitch during the glide is %.1f Hz, expected below %.1f Hz", asDouble(pitch), asDouble(limit));
    assertPitchWithinTheTape(run.output, run.moveFrame, run.glideFrames, TIME_LOW, TIME_MID);
}

void testShorterTimeRaisesThePitchOfTheRepeatsDuringTheGlide() {
    const TimeMoveRun run = runTimeJump(TIME_HIGH, TIME_LOW);
    const float pitch = pitchDuringTheGlide(run);
    const float limit = VOICE_TONE_HZ * (1.0f + PITCH_SHIFT_MIN_SHARE);
    if (!(pitch > limit))
        failWith("pitch during the glide is %.1f Hz, expected above %.1f Hz", asDouble(pitch), asDouble(limit));
    assertPitchWithinTheTape(run.output, run.moveFrame, run.glideFrames, TIME_HIGH, TIME_LOW);
}

void assertPitchReturnsAfterTheGlide(float from, float to) {
    const TimeMoveRun run = runTimeJump(from, to);
    // The pitch must have moved during the glide, or "back to the original" says nothing.
    const float during = pitchDuringTheGlide(run);
    if (std::fabs(during - VOICE_TONE_HZ) < VOICE_TONE_HZ * PITCH_SHIFT_MIN_SHARE)
        failWith("pitch during the glide is %.1f Hz: it never left the original", asDouble(during));
    TEST_ASSERT_FLOAT_WITHIN_MESSAGE(VOICE_TONE_HZ * PITCH_SETTLED_TOLERANCE, VOICE_TONE_HZ, pitchAfterTheGlide(run),
                                     "pitch after the glide is not the original");
}

void testPitchReturnsToTheOriginalAfterLongerTime() {
    assertPitchReturnsAfterTheGlide(TIME_LOW, TIME_MID);
}

void testPitchReturnsToTheOriginalAfterShorterTime() {
    assertPitchReturnsAfterTheGlide(TIME_HIGH, TIME_LOW);
}

// ================= SEND and the pedal move without clicks (criterion 7) =================

constexpr float SEND_BEFORE_JUMP = 0.2f;
constexpr float SEND_AFTER_JUMP = 0.9f;
constexpr float MOVE_RUN_SECONDS = 2.0f;
constexpr float MOVE_AT_SECONDS = 1.0f;

Signal toneThroughAMoveAt(const PanelState& before, const PanelState& after, size_t moveFrame) {
    const size_t frames = framesOf(MOVE_RUN_SECONDS);
    return play(steadyTone(frames, VOICE_TONE_HZ, TONE_LEVEL),
                [=](size_t start) { return start < moveFrame ? before : after; });
}

// The move has to act at all, or "no click" says nothing: the level after it over the level before it.
void assertLevelRatioAcrossTheMove(const Signal& output, size_t moveFrame, double expectedRatio) {
    const size_t window = framesOf(STEADY_TONE_SECONDS);
    const double before = asDouble(rmsOver(output, moveFrame - window, window));
    const double after = asDouble(rmsOver(output, output.size() - window, window));
    if (std::fabs(after / before - expectedRatio) > MOVE_RATIO_TOLERANCE * std::max(1.0, expectedRatio))
        failWith("level after / before is %.3f, expected %.3f", after / before, expectedRatio);
}

void testSendJumpingInOneBlockMakesNoClick() {
    const size_t moveFrame = blockAligned(framesOf(MOVE_AT_SECONDS));
    const Signal output =
        toneThroughAMoveAt(delayOnly(SEND_BEFORE_JUMP, KNOB_MIN), delayOnly(SEND_AFTER_JUMP, KNOB_MIN), moveFrame);
    assertLevelRatioAcrossTheMove(output, moveFrame, asDouble(SEND_AFTER_JUMP / SEND_BEFORE_JUMP));
    assertNoClick(output, VOICE_TONE_HZ * fx::test::CLICK_FMAX_PER_TONE);
}

void testPedalJumpingDownInOneBlockMakesNoClick() {
    const size_t moveFrame = blockAligned(framesOf(MOVE_AT_SECONDS));
    const PanelState up = delayOnly(SEND_AFTER_JUMP, KNOB_MIN);
    const Signal output = toneThroughAMoveAt(up, withPedal(up, KNOB_MIN), moveFrame);
    assertLevelRatioAcrossTheMove(output, moveFrame, asDouble(PEDAL_MIN / SEND_AFTER_JUMP));
    assertNoClick(output, VOICE_TONE_HZ * fx::test::CLICK_FMAX_PER_TONE);
}

// ================= FEEDBACK in SONG (criteria 8, 8a, 8b) =================

PanelState songAtFullFeedback(float time) { return withFeedback(delayOnly(KNOB_MAX, time), KNOB_MAX); }

// A bound on the loop's peak, from the input peak: the loop high-pass can overshoot (LOOP_TRANSIENT_ALLOWANCE), and
// when the delay is shorter than the burst the echoes pile up before the burst ends, up to 1 / (1 - feedback).
double songLoopPeakBound(size_t delayFrames, size_t burstFrames) {
    const double piledUp = delayFrames < burstFrames ? 1.0 / (1.0 - asDouble(SONG_FEEDBACK_MAX)) : 1.0;
    return asDouble(BURST_LEVEL) * LOOP_TRANSIENT_ALLOWANCE * piledUp;
}

// With a loop in place the silence after the burst at TIME 1 is up to about 26 min of audio (about 690 passes of
// 1.5 s at the bound above, with the margin). The run is streamed in chunks, so the memory stays small, and stops early
// once the tail has ended (in T9a the three runs take about 0.3, 1.2 and 5.7 s on the host).
void assertSongRepeatsDieOutToExactZeros(float time) {
    const size_t burstFrames = framesOf(BURST_SECONDS);
    const size_t delay = delayFramesAt(time);
    const size_t burstEnd = BURST_START + burstFrames;
    const size_t tail = fx::test::framesToFallBelow(songLoopPeakBound(delay, burstFrames),
                                                    asDouble(SONG_FEEDBACK_MAX), delay);
    const size_t zeroFrom = burstEnd + fx::test::withTailMargin(tail);
    const PanelState panel = songAtFullFeedback(time);

    const StreamPlan plan{0, burstEnd, zeroFrom + framesOf(EXACT_ZERO_CHECK_SECONDS), delay};
    const StreamedRun run =
        streamThroughNewBox(burstAt(BURST_HZ, burstEnd, burstFrames), [panel](size_t) { return panel; }, plan);
    assertEndedInExactZerosBefore(run, zeroFrom);
}

void testSongRepeatsDieOutAtTheShortestTime() { assertSongRepeatsDieOutToExactZeros(KNOB_MIN); }
void testSongRepeatsDieOutAtHalfTime() { assertSongRepeatsDieOutToExactZeros(TIME_HALF); }
void testSongRepeatsDieOutAtTheLongestTime() { assertSongRepeatsDieOutToExactZeros(KNOB_MAX); }

void testSongRepeatsFallByAtMostTheFeedbackEveryPass() {
    const size_t burstFrames = framesOf(BURST_SECONDS);
    const size_t delay = delayFramesAt(TIME_FOR_PASSES);
    const size_t pad = framesOf(PASS_WINDOW_PAD_SECONDS);
    const size_t frames = BURST_START + (PASSES_CHECKED + 1) * delay + burstFrames + 2 * pad;
    const Signal output = play(shortBurst(frames), songAtFullFeedback(TIME_FOR_PASSES));

    auto passRms = [&](size_t pass) {
        return rmsOver(output, BURST_START + pass * delay - pad, burstFrames + 2 * pad);
    };
    if (passRms(PASSES_BEFORE_DECAY_CHECK) < AUDIBLE_RMS)
        failWith("pass %zu is silent (rms %.6f): there are no passes to compare", PASSES_BEFORE_DECAY_CHECK,
                 asDouble(passRms(PASSES_BEFORE_DECAY_CHECK)));
    const double limitPerPass = asDouble(SONG_FEEDBACK_MAX) * (1.0 + DECAY_RATE_TOLERANCE);
    for (size_t pass = PASSES_BEFORE_DECAY_CHECK; pass < PASSES_CHECKED; ++pass) {
        const double rate = asDouble(passRms(pass + 1)) / asDouble(passRms(pass));
        if (rate > limitPerPass)
            failWith("pass %zu falls only to %.4f of pass %zu, limit %.4f", pass + 1, rate, pass, limitPerPass);
    }
}

void testBelowTheSharedRangeTheSwitchChangesNothing() {
    static_assert(FEEDBACK_BELOW_SHARED_RANGE < fx::delay::FEEDBACK_SHARED_KNOB_RANGE,
                  "this test is about the shared part of the knob");
    const size_t burstFrames = framesOf(BURST_SECONDS);
    const size_t delay = delayFramesAt(KNOB_MIN);
    const size_t toChaosAt = blockAligned(framesOf(TO_CHAOS_AT_SECONDS));
    const size_t backToSongAt = blockAligned(framesOf(BACK_TO_SONG_AT_SECONDS));
    const Signal input = shortBurst(framesOf(SHARED_RANGE_RUN_SECONDS));
    const PanelState song = withFeedback(delayOnly(KNOB_MAX, KNOB_MIN), FEEDBACK_BELOW_SHARED_RANGE, DelayMode::Song);
    PanelState chaos = song;
    chaos.mode = DelayMode::Chaos;

    const Signal withoutFlips = play(input, song);
    const Signal withFlips =
        play(input, [=](size_t start) { return start >= toChaosAt && start < backToSongAt ? chaos : song; });

    const size_t secondRepeat = BURST_START + burstFrames + delay;
    if (rmsOver(withoutFlips, secondRepeat, burstFrames) < AUDIBLE_RMS)
        failWith("no feedback is heard, so the flips prove nothing");
    for (size_t n = 0; n < withoutFlips.size(); ++n)
        if (withFlips[n] != withoutFlips[n]) failWith("the flips changed the output at frame %zu", n);
}

// ================= CHAOS (criteria 9 to 12) =================

PanelState chaosAtFullFeedback() { return withFeedback(delayOnly(KNOB_MAX, CHAOS_TIME), KNOB_MAX, DelayMode::Chaos); }

size_t chaosDelayFrames() { return delayFramesAt(CHAOS_TIME); }

// Longer than the loop, so the loop is fed the whole time at first and the oscillation is sustained, not a train of
// bursts with gaps of exact zeros between them (a click check would then depend on where the change falls).
size_t chaosBurstFrames() { return chaosDelayFrames() + framesOf(BURST_SECONDS); }
size_t chaosBurstEnd() { return BURST_START + chaosBurstFrames(); }

// A whole number of periods per loop (998.8 Hz for 1 kHz): otherwise the burst's tail meets its first repeat in
// antiphase (412.49 periods per loop) and a correct loop keeps quiet stretches, so the oscillation is not sustained.
float chaosToneHz() {
    const double loopSeconds = secondsOf(chaosDelayFrames());
    return static_cast<float>(std::round(asDouble(BURST_HZ) * loopSeconds) / loopSeconds);
}
Signal chaosBurst(size_t frames) { return burstAt(chaosToneHz(), frames, chaosBurstFrames()); }

// What a SONG loop could still leave by `windowStart` (burst RMS * SONG_FEEDBACK_MAX ^ passes), times
// OSCILLATION_OVER_SONG_LEFTOVER: a level only a self-oscillation reaches.
double oscillationFloorAt(size_t windowStart) {
    const double burstRms = asDouble(rmsOver(chaosBurst(chaosBurstEnd()), BURST_START, chaosBurstFrames()));
    const size_t passes = (windowStart - chaosBurstEnd()) / chaosDelayFrames();
    const double leftover = burstRms * std::pow(asDouble(SONG_FEEDBACK_MAX), static_cast<double>(passes));
    return OSCILLATION_OVER_SONG_LEFTOVER * leftover;
}

// The window is a sustained oscillation: above the floor in RMS, and never quieter than it in any 10 ms.
void assertSustainedOscillation(const Signal& window, size_t windowStart) {
    const double floor = oscillationFloorAt(windowStart);
    const double level = asDouble(fx::test::rms(window));
    if (!(level > floor)) failWith("no oscillation: rms %.4f, a SONG loop could leave up to %.4f", level, floor);
    const double quietest = asDouble(quietestRms(window, framesOf(OSCILLATION_WINDOW_SECONDS)));
    if (!(quietest >= floor)) failWith("not sustained: a 10 ms stretch has rms %.4f, floor %.4f", quietest, floor);
}

void testChaosAtFullFeedbackSelfOscillates() {
    const size_t frames = chaosBurstEnd() + framesOf(CHAOS_SECONDS_BEFORE_CHANGE + CHAOS_STEADY_WINDOW_SECONDS);
    const Signal output = play(chaosBurst(frames), chaosAtFullFeedback());
    const size_t lastSecond = framesOf(CHAOS_STEADY_WINDOW_SECONDS);
    assertSustainedOscillation(fx::test::slice(output, frames - lastSecond, lastSecond), frames - lastSecond);
}

void assertChaosStaysUnderTheCeiling(const Signal& input) {
    const Signal output = play(input, chaosAtFullFeedback());
    TEST_ASSERT_FALSE_MESSAGE(fx::test::containsNanOrInf(output), "NaN or Inf in the output");
    TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(output) <= fx::output::OUTPUT_CEILING, "the output went over the ceiling");
}

void testChaosNeverGoesOverTheCeilingAfterABurst() {
    assertChaosStaysUnderTheCeiling(shortBurst(framesOf(CEILING_RUN_SECONDS)));
}

void testChaosNeverGoesOverTheCeilingWithFullScaleNoise() {
    assertChaosStaysUnderTheCeiling(fx::test::whiteNoise(framesOf(CEILING_RUN_SECONDS), NOISE_FULL_SCALE, NOISE_SEED));
}

// T9c criterion 13: with each hiss placement and loop curve, at the loudest hiss, the output stays under the ceiling.
void testChaosNeverGoesOverTheCeilingWithAnyTapeCharacter() {
    const Signal input = fx::test::whiteNoise(framesOf(CEILING_RUN_SECONDS), NOISE_FULL_SCALE, NOISE_SEED);
    using fx::effects::HissPlacement;
    for (HissPlacement placement : {HissPlacement::ReadHead, HissPlacement::Loop})
        for (fx::effects::LoopSaturation saturation :
             {fx::effects::LoopSaturation::Knee, fx::effects::LoopSaturation::Cubic,
              fx::effects::LoopSaturation::RationalTanh}) {
            fx::effects::TapeCharacter character = fx::effects::TapeCharacter::configured();
            character.hissPlacement = placement;
            character.saturation = saturation;
            character.hissLevel = fx::delay::HISS_LEVEL_MAX;
            fx::test::BoxTarget box{character};
            const Signal output = fx::test::processInBlocks(box, input, chaosAtFullFeedback());
            TEST_ASSERT_FALSE_MESSAGE(fx::test::containsNanOrInf(output), "NaN or Inf in the output");
            TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(output) <= fx::output::OUTPUT_CEILING,
                                     "the output went over the ceiling");
        }
}

// A loop that gained 1.1 per pass without its clip would pass float range after ln(FLT_MAX / burst) / ln(1.1) passes
// and give Inf, then NaN (about 70 s of audio, streamed).
void testChaosAtTheShortestTimeNeverOverflowsToNanOrInf() {
    const size_t delay = delayFramesAt(KNOB_MIN);
    const double passes = std::ceil(std::log(asDouble(std::numeric_limits<float>::max()) / asDouble(BURST_LEVEL)) /
                                    std::log(asDouble(CHAOS_FEEDBACK_MAX)));
    const size_t total = fx::test::withTailMargin(static_cast<size_t>(passes) * delay);
    const PanelState panel = withFeedback(delayOnly(KNOB_MAX, KNOB_MIN), KNOB_MAX, DelayMode::Chaos);

    const StreamPlan plan{0, total, total, delay};
    const StreamedRun run = streamThroughNewBox(shortBurst(BURST_START + framesOf(BURST_SECONDS)),
                                                [panel](size_t) { return panel; }, plan);
    TEST_ASSERT_FALSE_MESSAGE(run.sawNanOrInf, "NaN or Inf in the output of a CHAOS loop");
}

size_t filterTailFrames(float cornerHz) { return fx::test::onePoleFramesToExactZero(cornerHz, LOOP_PEAK_AT_SWITCH); }

// The change adds at most SWITCH_CLICK_ALLOWANCE times the roughness of the steady oscillation.
void assertSmoothChangeOfAnOscillation(const Signal& head, size_t changeFrame, size_t watchUntil) {
    const size_t steadyFrames = framesOf(CHAOS_STEADY_WINDOW_SECONDS);
    const Signal steady = fx::test::slice(head, changeFrame - steadyFrames, steadyFrames);
    assertSustainedOscillation(steady, changeFrame - steadyFrames);

    const float highestHz = fx::delay::DELAY_LOOP_LOWPASS_HZ * fx::test::CLICK_FMAX_PER_TONE;
    const float steadyWorst = fx::test::detectClicks(steady, highestHz).worstRatio;
    const size_t lead = framesOf(CLICK_LEAD_SECONDS);
    const Signal around = fx::test::slice(head, changeFrame - lead, watchUntil - changeFrame + lead);
    const float changeWorst = fx::test::detectClicks(around, highestHz).worstRatio;
    const float allowed = std::max(SWITCH_CLICK_ALLOWANCE * steadyWorst, CHAOS_CLICK_FLOOR);
    if (changeWorst > allowed)
        failWith("worst click ratio around the change %.3f, allowed %.3f (steady oscillation %.3f)",
                 asDouble(changeWorst), asDouble(allowed), asDouble(steadyWorst));
}

// The change at four points of one loop: a burst train or a feedback that is not smoothed shows only at some of them.
size_t changeFrameAtPhase(size_t phase) {
    const size_t base = blockAligned(framesOf(CHAOS_SECONDS_BEFORE_CHANGE));
    return blockAligned(base + phase * chaosDelayFrames() / CHANGE_PHASES_PER_LOOP);
}

// Runs the CHAOS box to `after` at each of the phases. Phase 0 also streams on to `zeroLimitAfterChange` frames after
// the change and checks that the tail ended in exact zeros there: the other phases only watch the change.
void assertChaosChangeIsSmoothAtEveryPhase(const PanelState& after, size_t zeroLimitAfterChange) {
    const PanelState oscillating = chaosAtFullFeedback();
    for (size_t phase = 0; phase < CHANGE_PHASES_PER_LOOP; ++phase) {
        const size_t changeFrame = changeFrameAtPhase(phase);
        const size_t watchUntil = changeFrame + framesOf(SWITCH_WATCH_SECONDS);
        const size_t zeroFrom = changeFrame + zeroLimitAfterChange;
        const bool checksTail = phase == 0;
        const size_t total = checksTail ? zeroFrom + framesOf(EXACT_ZERO_CHECK_SECONDS) : watchUntil;

        const StreamPlan plan{watchUntil, watchUntil, total, chaosDelayFrames()};
        const StreamedRun run = streamThroughNewBox(
            chaosBurst(chaosBurstEnd()), [=](size_t start) { return start < changeFrame ? oscillating : after; }, plan);
        assertSmoothChangeOfAnOscillation(run.head, changeFrame, watchUntil);
        if (checksTail) assertEndedInExactZerosBefore(run, zeroFrom);
    }
}

// Turning FEEDBACK to 0 in CHAOS: the smoothing flushes to zero, the last pass drains the line, then the two loop
// filters ring out.
void testTurningFeedbackDownStopsTheOscillationWithoutAClick() {
    const size_t smoothing = framesOfMs(fx::delay::FEEDBACK_SMOOTHING_MS * TIMES_OF_CONFIGURED_TIME_TO_EXACT_ZERO);
    const size_t drain = smoothing + chaosDelayFrames() + filterTailFrames(fx::delay::DELAY_LOOP_LOWPASS_HZ) +
                         filterTailFrames(fx::delay::DELAY_LOOP_HIGHPASS_HZ);
    assertChaosChangeIsSmoothAtEveryPhase(withFeedback(chaosAtFullFeedback(), KNOB_MIN, DelayMode::Chaos),
                                          fx::test::withTailMargin(drain));
}

// Switching to SONG at FEEDBACK 1 brings the feedback from CHAOS_FEEDBACK_MAX down to SONG_FEEDBACK_MAX. Its click
// part guards against a gross discontinuity at the switch (a reset or a crossfade); the feedback smoothing itself is
// guarded by 11, which fails without it at every phase. The tail part guards that the repeats then die out as in 8.
void testSwitchingToSongWhileOscillatingBringsTheTailsDownWithoutAClick() {
    PanelState song = chaosAtFullFeedback();
    song.mode = DelayMode::Song;
    const size_t smoothing = framesOfMs(fx::delay::FEEDBACK_SMOOTHING_MS * SETTLE_TIMES_OF_CONFIGURED_TIME);
    const size_t dieOut = fx::test::framesToFallBelow(LOOP_PEAK_AT_SWITCH * LOOP_TRANSIENT_ALLOWANCE,
                                                      asDouble(SONG_FEEDBACK_MAX), chaosDelayFrames());
    assertChaosChangeIsSmoothAtEveryPhase(song, fx::test::withTailMargin(smoothing + dieOut));
}

// ================= The send's low end (criterion 13) =================

// The repeat gain at one frequency, in dB, of a settled sine: a whole number of periods, at least 2 s. The send
// smoothing and the send high-pass (a time constant of 1 / (2 pi fc)) settle within 10 of their times.
float repeatGainDbAt(float hz) {
    const size_t delay = delayFramesAt(KNOB_MIN);
    const float highpassTimeConstant = 1.0f / (2.0f * static_cast<float>(fx::test::PI) * fx::delay::SEND_HIGHPASS_HZ);
    const size_t settle = framesOf(fx::delay::SEND_SMOOTHING_MS / 1000.0f * SETTLE_TIMES_OF_CONFIGURED_TIME +
                                   SETTLE_TIMES_OF_CONFIGURED_TIME * highpassTimeConstant);
    const double periods = std::ceil(asDouble(LOW_END_MEASURE_SECONDS) * asDouble(hz));
    const size_t measured =
        static_cast<size_t>(std::lround(periods * fx::test::SAMPLE_RATE_HZ_DOUBLE / asDouble(hz)));
    const size_t frames = settle + delay + measured;
    const Signal input = fx::test::sine(frames, hz, BURST_LEVEL);
    const Signal output = play(input, delayOnly(KNOB_MAX, KNOB_MIN));
    return fx::test::gainDbAt(fx::test::slice(input, settle, measured),
                              fx::test::slice(output, settle + delay, measured), hz);
}

void testTheSendCutsTheLowEnd() {
    const float lowHz = fx::delay::SEND_HIGHPASS_HZ * LOW_END_QUARTER;
    const float lowDb = repeatGainDbAt(lowHz);
    const float referenceDb = repeatGainDbAt(BURST_HZ);
    if (!(lowDb <= referenceDb - LOW_END_CUT_MIN_DB))
        failWith("gain at %.0f Hz is %.2f dB, at 1 kHz %.2f dB: only %.2f dB below, wanted %.1f dB", asDouble(lowHz),
                 asDouble(lowDb), asDouble(referenceDb), asDouble(referenceDb - lowDb), asDouble(LOW_END_CUT_MIN_DB));
}
}  // namespace

void runDelayPanelTests() {
    RUN_TEST(testRepeatLevelIsProportionalToSendWithThePedalUnplugged);
    RUN_TEST(testSendAtZeroGivesExactZeros);
    RUN_TEST(testPedalAtZeroGivesTheSendOfPedalMin);
    RUN_TEST(testPedalInBetweenFollowsTheFormula);
    RUN_TEST(testAfterSettlingAtTimeZeroTheFirstRepeatComesAfterTheShortestTime);
    RUN_TEST(testAfterSettlingAtTimeOneTheFirstRepeatComesAfterTheLongestTime);
    RUN_TEST(testANewBoxTakesItsFirstPanelAtOnce);
    RUN_TEST(testTurningTimeSlowlyUpMakesNoClick);
    RUN_TEST(testJumpingTimeUpInOneBlockMakesNoClick);
    RUN_TEST(testJumpingTimeDownInOneBlockMakesNoClick);
    RUN_TEST(testLongerTimeLowersThePitchOfTheRepeatsDuringTheGlide);
    RUN_TEST(testShorterTimeRaisesThePitchOfTheRepeatsDuringTheGlide);
    RUN_TEST(testPitchReturnsToTheOriginalAfterLongerTime);
    RUN_TEST(testPitchReturnsToTheOriginalAfterShorterTime);
    RUN_TEST(testSendJumpingInOneBlockMakesNoClick);
    RUN_TEST(testPedalJumpingDownInOneBlockMakesNoClick);
    RUN_TEST(testSongRepeatsDieOutAtTheShortestTime);
    RUN_TEST(testSongRepeatsDieOutAtHalfTime);
    RUN_TEST(testSongRepeatsDieOutAtTheLongestTime);
    RUN_TEST(testSongRepeatsFallByAtMostTheFeedbackEveryPass);
    RUN_TEST(testBelowTheSharedRangeTheSwitchChangesNothing);
    RUN_TEST(testChaosAtFullFeedbackSelfOscillates);
    RUN_TEST(testChaosNeverGoesOverTheCeilingAfterABurst);
    RUN_TEST(testChaosNeverGoesOverTheCeilingWithFullScaleNoise);
    RUN_TEST(testChaosNeverGoesOverTheCeilingWithAnyTapeCharacter);
    RUN_TEST(testChaosAtTheShortestTimeNeverOverflowsToNanOrInf);
    RUN_TEST(testTurningFeedbackDownStopsTheOscillationWithoutAClick);
    RUN_TEST(testSwitchingToSongWhileOscillatingBringsTheTailsDownWithoutAClick);
    RUN_TEST(testTheSendCutsTheLowEnd);
}
