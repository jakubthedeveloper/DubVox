#include <unity.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <initializer_list>
#include <limits>
#include <optional>
#include <type_traits>
#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "click_detector.h"
#include "dsp/delay_line.h"
#include "dsp/flush_to_zero.h"
#include "dsp/one_pole_highpass.h"
#include "dsp/one_pole_lowpass.h"
#include "dsp/smoother.h"
#include "effects/fx_memory.h"
#include "effects/tape_delay.h"
#include "fx_config.h"
#include "generators.h"
#include "tail_bounds.h"

using fx::delay::CHAOS_FEEDBACK_MAX;
using fx::delay::SONG_FEEDBACK_MAX;
using fx::effects::TapeDelay;
using fx::test::Signal;

namespace {
constexpr float FULL_SCALE = 1.0f;
constexpr float UNITY_GAIN = 1.0f;
constexpr size_t IMPULSE_FRAME = 10;
// Signal after the expected repeat, so a late repeat would show up too.
constexpr size_t TAIL_FRAMES = 1000;
constexpr size_t TOO_LITTLE_MEMORY_FRAMES = 1000;
// Any time longer than the memory works; the test checks that this one is.
constexpr float DELAY_LONGER_THAN_THE_MEMORY_MS = 1500.0f;
// Enough input to wrap a small memory around several times.
constexpr size_t WRAP_ROUNDS = 3;
constexpr size_t GUARD_FRAMES = 1;
constexpr float GUARD_VALUE = 0.123f;
constexpr uint32_t GUARD_POSITION = 0xA5A5A5A5u;
constexpr float NOISE_SECONDS = 1.0f;
constexpr uint32_t NOISE_SEED = 11;
constexpr size_t NO_MEMORY_POINTER_FRAMES = 1000;
// Shorter than half a frame, so it rounds to 0 frames.
constexpr float TIME_BELOW_HALF_A_FRAME_MS = 0.001f;
constexpr float NEGATIVE_TIME_MS = -5.0f;
// The shortest delay that is not direct sound.
constexpr size_t ONE_FRAME = 1;
constexpr float HALF_SEND = 0.5f;
constexpr double MS_PER_SECOND = 1000.0;
// "Within 1 %" of the step: the meaning of every configured smoothing time.
constexpr double WITHIN_ONE_PERCENT = 0.01;

// Bursts: below the loop clip knee at the feedbacks used with them, so the loop is linear.
constexpr float BURST_LEVEL = 0.25f;
constexpr float BURST_SECONDS = 0.2f;
constexpr float BURST_FADE_SECONDS = 0.01f;
constexpr size_t BURST_START = 1000;
constexpr float BURST_HZ = 1000.0f;

// Criterion 4: the loop gain at each frequency, over the first and the second repeat of a burst.
constexpr float LOOP_TEST_FEEDBACK = 0.5f;
constexpr float LOOP_TEST_DELAY_MS = 1000.0f;
constexpr float LOOP_TEST_HZ[] = {50.0f, 100.0f, 1000.0f, 10000.0f};
// The two repeat windows hold the same burst; the loop filters' transients (time constants under 2 ms) have died out
// 10 ms into each window, and the Hann window weights its edges least: well under 1 % on the ratio.
constexpr double LOOP_GAIN_TOLERANCE = 0.01;
// The measured loop gain against the feedback times |H_LP H_HP|, relative: measured within 5.5e-5 at 50 Hz to 10 kHz
// (what is left of the transients and the window), so 1e-3 has a wide margin and still sees a missing filter (the
// loop high-pass alone is a factor 2.2 at 50 Hz, the low-pass alone 1.2 % at 1 kHz).
constexpr double LOOP_MODEL_TOLERANCE = 1e-3;

// Criterion 5.
constexpr float OSCILLATION_SECONDS = 60.0f;
constexpr float LAST_SECOND = 1.0f;

// Criteria 6 and 7: a steady tone, a jump of one setting at JUMP_AT_SECONDS, the levels before and after compared.
constexpr float VOICE_HZ = 220.0f;
constexpr float TONE_FADE_IN_SECONDS = 0.1f;
constexpr float JUMP_AT_SECONDS = 1.0f;
constexpr float JUMP_RUN_SECONDS = 2.5f;
constexpr float LEVEL_WINDOW_SECONDS = 0.5f;
constexpr float TONE_LEVEL = 0.5f;
constexpr float FEEDBACK_BEFORE_JUMP = 0.2f;
constexpr float FEEDBACK_AFTER_JUMP = 0.9f;
// The loop holds at most tone / (1 - feedback), so the fed-back tone stays at most at the knee: the loop is linear.
constexpr float FEEDBACK_TONE_LEVEL = fx::delay::DELAY_LOOP_CLIP_KNEE * (1.0f - FEEDBACK_AFTER_JUMP);
constexpr float SETTING_BEFORE_JUMP = 0.2f;
constexpr float SETTING_AFTER_JUMP = 0.9f;
// The level after the jump over the level before, against the one computed: settled windows, only scaled.
constexpr double JUMP_RATIO_TOLERANCE = 0.02;
constexpr float SILENCE_CHECK_SECONDS = 1.0f;

// Criterion 8: a repeat at a quarter of the send high-pass corner is this far below the repeat at 1 kHz.
constexpr float LOW_END_CUT_MIN_DB = 9.0f;
constexpr float LOW_END_QUARTER = 0.25f;
constexpr float LOW_END_SETTLE_SECONDS = 0.5f;
constexpr float LOW_END_MEASURE_SECONDS = 2.0f;

// Criterion 9, and the same ranges for the send and LEVEL.
constexpr float FAR_ABOVE_THE_MAXIMUM = 1000.0f;
constexpr float NEGATIVE_SETTING = -0.5f;
constexpr float CLAMP_RUN_SECONDS = 1.0f;
// The send at its top: the whole voice goes into the delay.
constexpr float FULL_SEND = 1.0f;
constexpr float AFTER_THE_NAN_BLOCK = 0.5f;

// Criterion 10: the T7 criterion 8 bound. The loop filters can overshoot a sample peak (their impulse responses sum
// in magnitude to up to 2 each), +20 dB is far above it; delays shorter than the burst pile up to 1 / (1 - feedback).
constexpr double LOOP_TRANSIENT_ALLOWANCE = 10.0;

// Criterion 11: a delay short enough that a smoothing from 0 would still be far from its target at the second repeat.
constexpr float SHORT_DELAY_MS = 1.0f;
constexpr float FIRST_SEND = 0.7f;
constexpr float FIRST_LEVEL = 0.6f;
constexpr float FIRST_FEEDBACK = 0.5f;
constexpr float IMPULSE_LEVEL = 0.5f;
// Float rounding of the few operations between the reference and the delay.
constexpr float FIRST_SETTINGS_TOLERANCE = 1e-6f;

__attribute__((format(printf, 1, 2))) void failWith(const char* format, ...) {
    char message[200];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(message, sizeof message, format, arguments);
    va_end(arguments);
    TEST_FAIL_MESSAGE(message);
}

double asDouble(float value) { return static_cast<double>(value); }
size_t framesOf(float seconds) { return fx::test::framesFor(seconds); }

// round(ms * fs / 1000), computed independently of the core, in double.
size_t expectedDelayFrames(float delayMs) {
    return static_cast<size_t>(std::lround(asDouble(delayMs) * fx::test::SAMPLE_RATE_HZ_DOUBLE / MS_PER_SECOND));
}

// A delay on its own full memory.
struct DelayWithMemory {
    std::vector<float> memory = std::vector<float>(fx::effects::DELAY_MEMORY_FRAMES);
    std::vector<uint32_t> positions = std::vector<uint32_t>(fx::effects::DELAY_MEMORY_FRAMES);
    TapeDelay delay{memory.data(), positions.data(), memory.size()};
};

// Send and LEVEL at 1, FEEDBACK 0: one repeat of the voice.
void atUnity(TapeDelay& delay) {
    delay.setSendGain(UNITY_GAIN);
    delay.setLevel(UNITY_GAIN);
    delay.setFeedback(0.0f);
}

Signal throughDelay(TapeDelay& delay, const Signal& input) {
    Signal output;
    output.reserve(input.size());
    for (float sample : input) output.push_back(delay.process(sample));
    return output;
}

// Runs `input` through the delay, calling `change` before frame `atFrame`.
Signal throughDelayWithAChange(TapeDelay& delay, const Signal& input, size_t atFrame,
                               const std::function<void(TapeDelay&)>& change) {
    Signal output;
    output.reserve(input.size());
    for (size_t n = 0; n < input.size(); ++n) {
        if (n == atFrame) change(delay);
        output.push_back(delay.process(input[n]));
    }
    return output;
}

// What the line takes from the voice: the send gain, then the send high-pass, flushed as the line write does.
Signal sentIntoTheLine(const Signal& voice, float sendGain) {
    fx::dsp::OnePoleHighpass highpass;
    highpass.setCornerHz(fx::delay::SEND_HIGHPASS_HZ);
    Signal sent;
    sent.reserve(voice.size());
    for (float sample : voice) sent.push_back(fx::dsp::flushToZero(highpass.process(sendGain * sample)));
    return sent;
}

Signal delayedBy(const Signal& signal, size_t frames) {
    Signal delayed(signal.size(), 0.0f);
    for (size_t n = frames; n < signal.size(); ++n) delayed[n] = signal[n - frames];
    return delayed;
}

void assertSameSamples(const Signal& expected, const Signal& actual) {
    TEST_ASSERT_EQUAL_size_t(expected.size(), actual.size());
    for (size_t n = 0; n < expected.size(); ++n) {
        if (!(actual[n] == expected[n]))
            failWith("frame %zu: expected %.9g, got %.9g", n, asDouble(expected[n]), asDouble(actual[n]));
    }
}

void assertImpulseComesOutAfter(TapeDelay& delay, size_t delayFrames, size_t inputFrames) {
    const Signal input = fx::test::impulse(inputFrames, IMPULSE_FRAME, FULL_SCALE);
    const Signal output = throughDelay(delay, input);

    const std::optional<size_t> arrival = fx::test::firstArrival(output, 0.0f);
    TEST_ASSERT_TRUE_MESSAGE(arrival.has_value(), "the impulse never came out");
    TEST_ASSERT_EQUAL_size_t(IMPULSE_FRAME + delayFrames, *arrival);
    assertSameSamples(delayedBy(sentIntoTheLine(input, UNITY_GAIN), delayFrames), output);
}

void assertImpulseComesOutAfterTheDelayTime(float delayMs) {
    DelayWithMemory rig;
    atUnity(rig.delay);
    rig.delay.setDelayMs(delayMs);
    const size_t delayFrames = expectedDelayFrames(delayMs);
    assertImpulseComesOutAfter(rig.delay, delayFrames, IMPULSE_FRAME + delayFrames + TAIL_FRAMES);
}

void testWithEnoughMemoryAnImpulseComesOutAfterTheDelayTimeInWholeFrames() {
    assertImpulseComesOutAfterTheDelayTime(fx::delay::TIME_AT_KNOB_MIN_MS);
    assertImpulseComesOutAfterTheDelayTime(fx::delay::TIME_AT_KNOB_MAX_MS);
}

void testWithTooLittleMemoryTheDelayIsTheLongestTheMemoryHoldsAndStaysInsideIt() {
    std::vector<float> memoryWithGuards(GUARD_FRAMES + TOO_LITTLE_MEMORY_FRAMES + GUARD_FRAMES, GUARD_VALUE);
    std::vector<uint32_t> positionsWithGuards(GUARD_FRAMES + TOO_LITTLE_MEMORY_FRAMES + GUARD_FRAMES, GUARD_POSITION);
    TapeDelay delay(memoryWithGuards.data() + GUARD_FRAMES, positionsWithGuards.data() + GUARD_FRAMES,
                    TOO_LITTLE_MEMORY_FRAMES);
    atUnity(delay);
    delay.setDelayMs(DELAY_LONGER_THAN_THE_MEMORY_MS);
    TEST_ASSERT_TRUE(expectedDelayFrames(DELAY_LONGER_THAN_THE_MEMORY_MS) > TOO_LITTLE_MEMORY_FRAMES);

    assertImpulseComesOutAfter(delay, TOO_LITTLE_MEMORY_FRAMES - 1, WRAP_ROUNDS * TOO_LITTLE_MEMORY_FRAMES);

    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.front());
    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.back());
    TEST_ASSERT_EQUAL_HEX32(GUARD_POSITION, positionsWithGuards.front());
    TEST_ASSERT_EQUAL_HEX32(GUARD_POSITION, positionsWithGuards.back());
}

void assertSilentForFullScaleNoise(float* memory, uint32_t* positions, size_t frames) {
    TapeDelay delay(memory, positions, frames);
    atUnity(delay);
    delay.setFeedback(SONG_FEEDBACK_MAX);
    delay.setDelayMs(fx::delay::TIME_AT_KNOB_MIN_MS);
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);

    for (float sample : throughDelay(delay, noise)) TEST_ASSERT_TRUE_MESSAGE(sample == 0.0f, "not exactly 0");
}

void testWithNoMemoryTheDelayGivesSilence() {
    assertSilentForFullScaleNoise(nullptr, nullptr, 0);
    assertSilentForFullScaleNoise(nullptr, nullptr, NO_MEMORY_POINTER_FRAMES);
    float singleFrame = 0.0f;
    uint32_t singlePosition = 0;
    assertSilentForFullScaleNoise(&singleFrame, &singlePosition, 1);
}

// The tape positions are part of the delay's memory: without them there is no tape to read, as without samples.
void testWithNoTapePositionsTheDelayGivesSilence() {
    std::vector<float> memory(fx::effects::DELAY_MEMORY_FRAMES);
    assertSilentForFullScaleNoise(memory.data(), nullptr, memory.size());
}

void testBeforeAnyDelayTimeIsSetTheDelayGivesNoDirectSound() {
    DelayWithMemory rig;
    atUnity(rig.delay);

    assertImpulseComesOutAfter(rig.delay, ONE_FRAME, IMPULSE_FRAME + TAIL_FRAMES);
}

void testATimeOfZeroFramesOrNoTimeAtAllGivesTheShortestDelayNotDirectSound() {
    const float notANumber = std::numeric_limits<float>::quiet_NaN();
    for (float delayMs : {TIME_BELOW_HALF_A_FRAME_MS, 0.0f, NEGATIVE_TIME_MS, notANumber}) {
        DelayWithMemory rig;
        atUnity(rig.delay);
        rig.delay.setDelayMs(delayMs);

        assertImpulseComesOutAfter(rig.delay, ONE_FRAME, IMPULSE_FRAME + TAIL_FRAMES);
    }
}

// ---- Criterion 3: with FEEDBACK 0 there is one repeat, the voice through the send.

void testWithFeedbackZeroTheRepeatIsTheSentVoiceDelayedOnce() {
    DelayWithMemory rig;
    rig.delay.setSendGain(HALF_SEND);
    rig.delay.setLevel(UNITY_GAIN);
    rig.delay.setFeedback(0.0f);
    rig.delay.setDelayMs(fx::delay::TIME_AT_KNOB_MIN_MS);
    const Signal voice = fx::test::whiteNoise(framesOf(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);

    assertSameSamples(delayedBy(sentIntoTheLine(voice, HALF_SEND), expectedDelayFrames(fx::delay::TIME_AT_KNOB_MIN_MS)),
                      throughDelay(rig.delay, voice));
}

// ---- Criterion 4: the loop never raises a frequency above the feedback.

// The TPT one-pole is the bilinear transform of the analog one-pole with a prewarped corner: on the unit circle
// s = j tan(w / 2) and wc = tan(pi fc / fs) (Zavalishin, The Art of VA Filter Design, ch. 3).
double prewarped(double hz) { return std::tan(fx::test::PI * hz / fx::test::SAMPLE_RATE_HZ_DOUBLE); }

std::complex<double> loopFiltersAt(double hz) {
    const std::complex<double> s(0.0, prewarped(hz));
    const double lowCorner = prewarped(asDouble(fx::delay::DELAY_LOOP_LOWPASS_HZ));
    const double highCorner = prewarped(asDouble(fx::delay::DELAY_LOOP_HIGHPASS_HZ));
    return lowCorner / (s + lowCorner) * (s / (s + highCorner));
}

Signal burstAt(float hz, float level, size_t frames) {
    return fx::test::sineBurst(frames, hz, level, BURST_START, framesOf(BURST_SECONDS), framesOf(BURST_FADE_SECONDS));
}

// The second repeat over the first, at `hz`, without the fades.
double loopGainAt(float hz) {
    DelayWithMemory rig;
    atUnity(rig.delay);
    rig.delay.setFeedback(LOOP_TEST_FEEDBACK);
    rig.delay.setDelayMs(LOOP_TEST_DELAY_MS);
    const size_t delay = expectedDelayFrames(LOOP_TEST_DELAY_MS);
    const size_t burst = framesOf(BURST_SECONDS);
    const size_t fade = framesOf(BURST_FADE_SECONDS);
    const Signal output = throughDelay(rig.delay, burstAt(hz, BURST_LEVEL, BURST_START + 2 * delay + burst));
    const auto repeat = [&](size_t pass) {
        return fx::test::amplitudeAt(fx::test::slice(output, BURST_START + pass * delay + fade, burst - 2 * fade), hz);
    };
    return asDouble(repeat(2)) / asDouble(repeat(1));
}

void testTheLoopNeverRaisesAFrequencyAboveTheFeedback() {
    const double limit = asDouble(LOOP_TEST_FEEDBACK) * (1.0 + LOOP_GAIN_TOLERANCE);
    for (float hz : LOOP_TEST_HZ) {
        const double gain = loopGainAt(hz);
        if (gain > limit) failWith("%.0f Hz: loop gain %.4f, above the feedback %.4f", asDouble(hz), gain, limit);
    }
}

// The feedback times the loop filters' gain, at every frequency: a loop without one of its filters fails here.
void testTheLoopGainFollowsTheLoopFilters() {
    for (float hz : LOOP_TEST_HZ) {
        const double expected = asDouble(LOOP_TEST_FEEDBACK) * std::abs(loopFiltersAt(asDouble(hz)));
        const double gain = loopGainAt(hz);
        if (std::fabs(gain - expected) > LOOP_MODEL_TOLERANCE * expected)
            failWith("%.0f Hz: loop gain %.5f, expected %.5f from the loop filters", asDouble(hz), gain, expected);
    }
}

// ---- Criterion 5: the loop clip bounds a self-oscillating loop.

void testWithFeedbackAboveOneTheLoopClipBoundsTheLevel() {
    DelayWithMemory rig;
    atUnity(rig.delay);
    rig.delay.setFeedback(CHAOS_FEEDBACK_MAX);
    rig.delay.setDelayMs(fx::delay::TIME_AT_KNOB_MIN_MS);
    const size_t frames = framesOf(OSCILLATION_SECONDS);
    const Signal input = burstAt(BURST_HZ, FULL_SCALE, BURST_START + framesOf(BURST_SECONDS));
    const double inputPeak = asDouble(fx::test::peak(sentIntoTheLine(input, UNITY_GAIN)));
    const double bound = asDouble(fx::delay::DELAY_LOOP_CLIP_CEILING) + inputPeak;
    float lastSecondPeak = 0.0f;
    for (size_t n = 0; n < frames; ++n) {
        const float output = rig.delay.process(n < input.size() ? input[n] : 0.0f);
        if (!std::isfinite(output)) failWith("NaN or Inf at frame %zu", n);
        if (asDouble(std::fabs(output)) > bound) failWith("%.4f at frame %zu, above %.4f", asDouble(output), n, bound);
        if (n >= frames - framesOf(LAST_SECOND)) lastSecondPeak = std::max(lastSecondPeak, std::fabs(output));
    }
    // A loop that did not oscillate would prove nothing: an oscillation is held by the clip, above its knee.
    if (!(lastSecondPeak > fx::delay::DELAY_LOOP_CLIP_KNEE))
        failWith("no oscillation: the last second peaks at %.4f", asDouble(lastSecondPeak));
}

// ---- Criteria 6 and 7: FEEDBACK, SEND and LEVEL move without clicks.

Signal steadyTone(float level) {
    const size_t frames = framesOf(JUMP_RUN_SECONDS);
    const size_t fade = framesOf(TONE_FADE_IN_SECONDS);
    return fx::test::sineBurst(frames, VOICE_HZ, level, 0, frames + fade, fade);
}

size_t jumpFrame() { return framesOf(JUMP_AT_SECONDS); }

double levelAfterOverBefore(const Signal& output) {
    const size_t window = framesOf(LEVEL_WINDOW_SECONDS);
    const double before = asDouble(fx::test::rms(fx::test::slice(output, jumpFrame() - window, window)));
    const double after = asDouble(fx::test::rms(fx::test::slice(output, output.size() - window, window)));
    return after / before;
}

void assertJumpActsWithoutAClick(const Signal& output, double expectedRatio) {
    const double ratio = levelAfterOverBefore(output);
    if (std::fabs(ratio - expectedRatio) > JUMP_RATIO_TOLERANCE * expectedRatio)
        failWith("level after / before is %.4f, expected %.4f", ratio, expectedRatio);
    const fx::test::ClickReport report = fx::test::detectClicks(output, VOICE_HZ * fx::test::CLICK_FMAX_PER_TONE);
    if (report.found)
        failWith("click at frame %zu, worst ratio %.2f", report.firstFrame, asDouble(report.worstRatio));
}

// The settled repeats of a tone through a loop of gain g: |1 / (1 - g H e^(-j w D))|, H the loop filters.
double settledLoopLevel(double feedback, double hz, size_t delayFrames) {
    const double turn = -2.0 * fx::test::PI * hz * static_cast<double>(delayFrames) / fx::test::SAMPLE_RATE_HZ_DOUBLE;
    return 1.0 / std::abs(1.0 - feedback * loopFiltersAt(hz) * std::polar(1.0, turn));
}

void testAFeedbackJumpIsSmoothedWithoutAClick() {
    DelayWithMemory rig;
    atUnity(rig.delay);
    rig.delay.setFeedback(FEEDBACK_BEFORE_JUMP);
    rig.delay.setDelayMs(fx::delay::TIME_AT_KNOB_MIN_MS);
    const size_t delay = expectedDelayFrames(fx::delay::TIME_AT_KNOB_MIN_MS);
    const Signal output = throughDelayWithAChange(rig.delay, steadyTone(FEEDBACK_TONE_LEVEL), jumpFrame(),
                                                  [](TapeDelay& d) { d.setFeedback(FEEDBACK_AFTER_JUMP); });
    const double expected = settledLoopLevel(asDouble(FEEDBACK_AFTER_JUMP), asDouble(VOICE_HZ), delay) /
                            settledLoopLevel(asDouble(FEEDBACK_BEFORE_JUMP), asDouble(VOICE_HZ), delay);
    assertJumpActsWithoutAClick(output, expected);
}

Signal toneThroughAJump(const std::function<void(TapeDelay&, float)>& set, float after) {
    DelayWithMemory rig;
    atUnity(rig.delay);
    set(rig.delay, SETTING_BEFORE_JUMP);
    rig.delay.setDelayMs(fx::delay::TIME_AT_KNOB_MIN_MS);
    return throughDelayWithAChange(rig.delay, steadyTone(TONE_LEVEL), jumpFrame(),
                                   [&](TapeDelay& d) { set(d, after); });
}

void setSend(TapeDelay& delay, float sendGain) { delay.setSendGain(sendGain); }
void setLevel(TapeDelay& delay, float level) { delay.setLevel(level); }

void testASendJumpIsSmoothedWithoutAClick() {
    assertJumpActsWithoutAClick(toneThroughAJump(setSend, SETTING_AFTER_JUMP),
                                asDouble(SETTING_AFTER_JUMP / SETTING_BEFORE_JUMP));
}

void testALevelJumpIsSmoothedWithoutAClick() {
    assertJumpActsWithoutAClick(toneThroughAJump(setLevel, SETTING_AFTER_JUMP),
                                asDouble(SETTING_AFTER_JUMP / SETTING_BEFORE_JUMP));
}

// A smoothing whose step reaches 1 % in T falls by exp(ln(0.01) / (T fs)) per sample; computed in double.
size_t smoothingFramesToExactZero(float msToWithinOnePercent, double start) {
    const double frames = asDouble(msToWithinOnePercent) * fx::test::SAMPLE_RATE_HZ_DOUBLE / MS_PER_SECOND;
    return fx::test::framesToFallBelow(start, std::exp(std::log(WITHIN_ONE_PERCENT) / frames), 1);
}

void assertExactZerosFrom(const Signal& output, size_t zeroFrom) {
    TEST_ASSERT_TRUE_MESSAGE(zeroFrom < output.size(), "the run ends before the bound");
    for (size_t n = zeroFrom; n < output.size(); ++n) {
        if (!(output[n] == 0.0f))
            failWith("not exactly 0 at frame %zu (%.3g), bound %zu", n, asDouble(output[n]), zeroFrom);
    }
}

Signal toneLongEnoughFor(size_t frames) {
    const size_t fade = framesOf(TONE_FADE_IN_SECONDS);
    return fx::test::sineBurst(frames, VOICE_HZ, TONE_LEVEL, 0, frames + fade, fade);
}

// SEND to 0: the send smoothing flushes to 0 from at most 1, then the send high-pass ends its tail from at most the
// tone peak (its state is a convex mix of its input), then the line delivers the last of it.
void testSendToZeroEndsInExactZeros() {
    const size_t delay = expectedDelayFrames(fx::delay::TIME_AT_KNOB_MIN_MS);
    const size_t zeroFrom = jumpFrame() + delay +
                            fx::test::withTailMargin(
                                smoothingFramesToExactZero(fx::delay::SEND_SMOOTHING_MS, asDouble(UNITY_GAIN)) +
                                fx::test::onePoleFramesToExactZero(fx::delay::SEND_HIGHPASS_HZ, asDouble(TONE_LEVEL)));
    DelayWithMemory rig;
    atUnity(rig.delay);
    rig.delay.setDelayMs(fx::delay::TIME_AT_KNOB_MIN_MS);
    const Signal tone = toneLongEnoughFor(zeroFrom + framesOf(SILENCE_CHECK_SECONDS));
    const Signal output =
        throughDelayWithAChange(rig.delay, tone, jumpFrame(), [](TapeDelay& d) { d.setSendGain(0.0f); });
    assertExactZerosFrom(output, zeroFrom);
}

// LEVEL to 0: the output is the level times the repeats, so it is exact 0 once the level smoothing is.
void testLevelToZeroEndsInExactZeros() {
    const size_t zeroFrom =
        jumpFrame() +
        fx::test::withTailMargin(smoothingFramesToExactZero(fx::delay::LEVEL_SMOOTHING_MS, asDouble(UNITY_GAIN)));
    DelayWithMemory rig;
    atUnity(rig.delay);
    rig.delay.setDelayMs(fx::delay::TIME_AT_KNOB_MIN_MS);
    const Signal tone = toneLongEnoughFor(zeroFrom + framesOf(SILENCE_CHECK_SECONDS));
    const Signal output = throughDelayWithAChange(rig.delay, tone, jumpFrame(), [](TapeDelay& d) { d.setLevel(0.0f); });
    assertExactZerosFrom(output, zeroFrom);
}

// ---- Criterion 8: the send high-pass cuts the low end of what goes into the delay.

float repeatGainDbAt(float hz) {
    DelayWithMemory rig;
    atUnity(rig.delay);
    rig.delay.setDelayMs(fx::delay::TIME_AT_KNOB_MIN_MS);
    const size_t delay = expectedDelayFrames(fx::delay::TIME_AT_KNOB_MIN_MS);
    const size_t settle = framesOf(LOW_END_SETTLE_SECONDS);
    const size_t measured = framesOf(LOW_END_MEASURE_SECONDS);
    const Signal input = fx::test::sine(settle + delay + measured, hz, BURST_LEVEL);
    const Signal output = throughDelay(rig.delay, input);
    return fx::test::gainDbAt(fx::test::slice(input, settle, measured),
                              fx::test::slice(output, settle + delay, measured), hz);
}

void testTheSendCutsTheLowEnd() {
    const float lowHz = fx::delay::SEND_HIGHPASS_HZ * LOW_END_QUARTER;
    const float lowDb = repeatGainDbAt(lowHz);
    const float referenceDb = repeatGainDbAt(BURST_HZ);
    if (!(lowDb <= referenceDb - LOW_END_CUT_MIN_DB))
        failWith("gain at %.0f Hz is %.2f dB, at 1 kHz %.2f dB", asDouble(lowHz), asDouble(lowDb),
                 asDouble(referenceDb));
}

// ---- Criterion 9: the feedback is kept between 0 and CHAOS_FEEDBACK_MAX.

Signal burstThroughFeedback(float feedback) {
    DelayWithMemory rig;
    atUnity(rig.delay);
    rig.delay.setFeedback(feedback);
    rig.delay.setDelayMs(fx::delay::TIME_AT_KNOB_MIN_MS);
    return throughDelay(rig.delay, burstAt(BURST_HZ, BURST_LEVEL, framesOf(CLAMP_RUN_SECONDS)));
}

constexpr float INFINITY_VALUE = std::numeric_limits<float>::infinity();
constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();

void testFeedbackAboveTheChaosMaximumGivesTheMaximum() {
    const Signal atMaximum = burstThroughFeedback(CHAOS_FEEDBACK_MAX);
    TEST_ASSERT_TRUE_MESSAGE(fx::test::rms(atMaximum) > fx::test::rms(burstThroughFeedback(0.0f)),
                             "the feedback did nothing");
    for (float above : {FAR_ABOVE_THE_MAXIMUM, INFINITY_VALUE})
        assertSameSamples(atMaximum, burstThroughFeedback(above));
}

void testNegativeOrMissingFeedbackGivesNoFeedback() {
    const Signal atZero = burstThroughFeedback(0.0f);
    for (float below : {NEGATIVE_SETTING, -INFINITY_VALUE, NOT_A_NUMBER})
        assertSameSamples(atZero, burstThroughFeedback(below));
}

// ---- The send is kept within 0..1 and LEVEL within 0..DELAY_LEVEL_MAX, NaN giving 0, as the feedback is: a NaN
// kept in a smoother would stay there and poison the send high-pass, the line and the loop filters for good.

// The setting under test is the first one given, so it is taken at once.
Signal burstThroughSend(float sendGain) {
    DelayWithMemory rig;
    rig.delay.setSendGain(sendGain);
    rig.delay.setLevel(UNITY_GAIN);
    rig.delay.setFeedback(0.0f);
    rig.delay.setDelayMs(fx::delay::TIME_AT_KNOB_MIN_MS);
    return throughDelay(rig.delay, burstAt(BURST_HZ, BURST_LEVEL, framesOf(CLAMP_RUN_SECONDS)));
}

Signal burstThroughLevel(float level) {
    DelayWithMemory rig;
    rig.delay.setSendGain(UNITY_GAIN);
    rig.delay.setLevel(level);
    rig.delay.setFeedback(0.0f);
    rig.delay.setDelayMs(fx::delay::TIME_AT_KNOB_MIN_MS);
    return throughDelay(rig.delay, burstAt(BURST_HZ, BURST_LEVEL, framesOf(CLAMP_RUN_SECONDS)));
}

void testASendAboveFullGivesTheFullSend() {
    const Signal atFull = burstThroughSend(FULL_SEND);
    TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(atFull) > 0.0f, "the full send gave nothing");
    for (float above : {FAR_ABOVE_THE_MAXIMUM, INFINITY_VALUE}) assertSameSamples(atFull, burstThroughSend(above));
}

void testANegativeOrMissingSendGivesNoSend() {
    const Signal atZero = burstThroughSend(0.0f);
    for (float below : {NEGATIVE_SETTING, -INFINITY_VALUE, NOT_A_NUMBER})
        assertSameSamples(atZero, burstThroughSend(below));
}

void testALevelAboveTheMaximumGivesTheMaximum() {
    const Signal atMaximum = burstThroughLevel(fx::delay::DELAY_LEVEL_MAX);
    TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(atMaximum) > 0.0f, "the maximum LEVEL gave nothing");
    for (float above : {FAR_ABOVE_THE_MAXIMUM, INFINITY_VALUE}) assertSameSamples(atMaximum, burstThroughLevel(above));
}

void testANegativeOrMissingLevelGivesNoLevel() {
    const Signal atZero = burstThroughLevel(0.0f);
    for (float below : {NEGATIVE_SETTING, -INFINITY_VALUE, NOT_A_NUMBER})
        assertSameSamples(atZero, burstThroughLevel(below));
}

// A running delay gets a NaN setting for one block, then a valid one: the output must come back, finite and not
// silent.
void assertAValidSettingAfterANanBlockGivesFiniteOutput(const std::function<void(TapeDelay&, float)>& set) {
    DelayWithMemory rig;
    atUnity(rig.delay);
    rig.delay.setDelayMs(fx::delay::TIME_AT_KNOB_MIN_MS);
    set(rig.delay, NOT_A_NUMBER);
    const size_t oneBlock = static_cast<size_t>(fx::audio::BLOCK_FRAMES);
    const Signal output = throughDelayWithAChange(rig.delay, steadyTone(TONE_LEVEL), oneBlock,
                                                  [&](TapeDelay& d) { set(d, AFTER_THE_NAN_BLOCK); });
    for (size_t n = 0; n < output.size(); ++n) {
        if (!std::isfinite(output[n])) failWith("NaN or Inf at frame %zu", n);
    }
    TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(output) > 0.0f, "the valid setting gave nothing");
}

void testAfterANanSendBlockAValidSendGivesFiniteOutput() {
    assertAValidSettingAfterANanBlockGivesFiniteOutput(setSend);
}

void testAfterANanLevelBlockAValidLevelGivesFiniteOutput() {
    assertAValidSettingAfterANanBlockGivesFiniteOutput(setLevel);
}

// ---- Criterion 10: at the SONG maximum the loop ends in exact zeros, in its output and in every cell of its memory.

// Streams the run: the output is not kept. It stops early once the output has been exact 0 for a whole round of the
// memory, a pass and the loop filters' tails: by then every filter state is 0, nothing more is fed back, and every
// cell has been written with 0.
void assertSongLoopEndsInExactZeros(float delayMs) {
    DelayWithMemory rig;
    atUnity(rig.delay);
    rig.delay.setFeedback(SONG_FEEDBACK_MAX);
    rig.delay.setDelayMs(delayMs);
    const size_t delay = expectedDelayFrames(delayMs);
    const size_t burst = framesOf(BURST_SECONDS);
    const Signal input = burstAt(BURST_HZ, BURST_LEVEL, BURST_START + burst);
    const double piledUp = delay < burst ? 1.0 / (1.0 - asDouble(SONG_FEEDBACK_MAX)) : 1.0;
    const double peakBound = asDouble(BURST_LEVEL) * LOOP_TRANSIENT_ALLOWANCE * piledUp;
    const size_t passesFrames = fx::test::framesToFallBelow(peakBound, asDouble(SONG_FEEDBACK_MAX), delay);
    const size_t outputZeroFrom = input.size() + fx::test::withTailMargin(passesFrames);
    const size_t cellsZeroFrom = outputZeroFrom + fx::dsp::DelayLine::framesToHold(rig.memory.size());
    const size_t quietToStop = rig.memory.size() + delay +
                               fx::test::onePoleFramesToExactZero(fx::delay::DELAY_LOOP_HIGHPASS_HZ, peakBound);

    std::optional<size_t> lastNonZero;
    size_t frame = 0;
    for (; frame < cellsZeroFrom; ++frame) {
        const float output = rig.delay.process(frame < input.size() ? input[frame] : 0.0f);
        // LEVEL is exactly 1, so the output is the line cell just read: one below the flush threshold was written
        // without the flush.
        if (output != 0.0f && std::fabs(output) < fx::audio::EXACT_ZERO_BELOW)
            failWith("%.0f ms: %.3g at frame %zu, below the flush threshold", asDouble(delayMs), asDouble(output),
                     frame);
        if (!(output == 0.0f)) lastNonZero = frame;
        const size_t quietSince = lastNonZero ? *lastNonZero + 1 : 0;
        if (frame >= input.size() && frame + 1 - quietSince >= quietToStop) break;
    }
    TEST_ASSERT_TRUE_MESSAGE(lastNonZero.has_value(), "no repeats at all");
    if (*lastNonZero >= outputZeroFrom)
        failWith("%.0f ms: output not exact 0 from frame %zu: non-zero at %zu", asDouble(delayMs), outputZeroFrom,
                 *lastNonZero);
    // Repeats must have gone round the loop many times, or the bound says nothing.
    TEST_ASSERT_TRUE_MESSAGE(*lastNonZero > input.size() + 2 * delay, "the loop did not repeat");
    for (size_t cell = 0; cell < rig.memory.size(); ++cell) {
        if (!(rig.memory[cell] == 0.0f))
            failWith("cell %zu is %.3g at frame %zu", cell, asDouble(rig.memory[cell]), frame);
    }
}

void testAtTheSongMaximumTheLoopEndsInExactZerosAtTheShortestDelay() {
    assertSongLoopEndsInExactZeros(fx::delay::TIME_AT_KNOB_MIN_MS);
}

void testAtTheSongMaximumTheLoopEndsInExactZerosAtTheLongestDelay() {
    assertSongLoopEndsInExactZeros(fx::delay::TIME_AT_KNOB_MAX_MS);
}

// ---- Criterion 11: a new delay takes its first settings at once.

void testANewDelayTakesItsFirstSettingsAtOnce() {
    DelayWithMemory rig;
    rig.delay.setSendGain(FIRST_SEND);
    rig.delay.setLevel(FIRST_LEVEL);
    rig.delay.setFeedback(FIRST_FEEDBACK);
    rig.delay.setDelayMs(SHORT_DELAY_MS);
    const size_t delay = expectedDelayFrames(SHORT_DELAY_MS);
    const Signal input = fx::test::impulse(3 * delay, 0, IMPULSE_LEVEL);
    const Signal output = throughDelay(rig.delay, input);

    // The first repeat is the sent impulse; the second adds the first through the (fresh) loop filters and feedback.
    const Signal sent = sentIntoTheLine(input, FIRST_SEND);
    fx::dsp::OnePoleLowpass loopLowpass;
    loopLowpass.setCornerHz(fx::delay::DELAY_LOOP_LOWPASS_HZ);
    fx::dsp::OnePoleHighpass loopHighpass;
    loopHighpass.setCornerHz(fx::delay::DELAY_LOOP_HIGHPASS_HZ);
    const float firstRepeat = sent[0];
    const float secondRepeat = sent[delay] + FIRST_FEEDBACK * loopHighpass.process(loopLowpass.process(firstRepeat));
    TEST_ASSERT_FLOAT_WITHIN_MESSAGE(FIRST_SETTINGS_TOLERANCE, FIRST_LEVEL * firstRepeat, output[delay],
                                     "SEND or LEVEL not taken at once");
    TEST_ASSERT_FLOAT_WITHIN_MESSAGE(FIRST_SETTINGS_TOLERANCE, FIRST_LEVEL * secondRepeat, output[2 * delay],
                                     "FEEDBACK not taken at once");
}

// ================= T9b: TIME moves the tape motor =================

// The glide against the model of the read head's tests (test_dsp), in double and independent of the implementation but
// for the glide's per-frame coefficient: its own one-pole recursion on the speed, its own tape added up frame by frame,
// and its own read point m(n), whose tape since is the tape between the heads (L = 1 here), linear between frames.

// The one value the model takes from the implementation: the glide's per-frame coefficient, from the Smoother over
// TIME_GLIDE_MS (its own tests prove its time). With it, the head's read point and the model's agree within 0.025 frame
// in the fastest glide; the same coefficient computed in double from TIME_GLIDE_MS is 6.7e-9 above the float one, and
// that alone moves the model's read point by up to 0.69 frame there (both measured at level 3).
double glideKeep() {
    fx::dsp::Smoother share;
    share.setTimeMs(fx::delay::TIME_GLIDE_MS);
    share.reset(1.0f);
    share.setTarget(0.0f);
    return asDouble(share.next());
}

// The model adds up at most a few hundred thousand speeds in double: its tape is exact to far better than this share
// of L.
constexpr double MODEL_ROUNDING = 1e-9;

// The tape in double. Frame n's read point m(n) is a frame number, fractional; none until the tape since frame 0 is L.
class ModelTape {
 public:
    explicit ModelTape(size_t firstDelayFrames) : keep_(glideKeep()) { setDelay(firstDelayFrames); }

    void setDelay(size_t frames) {
        from_ = speed_;
        target_ = 1.0 / static_cast<double>(frames);
        share_ = positions_.empty() ? 0.0 : 1.0;
    }

    std::optional<double> next() {
        share_ *= keep_;
        speed_ = target_ + share_ * (from_ - target_);
        positions_.push_back((positions_.empty() ? 0.0 : positions_.back()) + speed_);
        const size_t now = positions_.size() - 1;
        if (positions_[now] - positions_[0] < 1.0 - MODEL_ROUNDING) return std::nullopt;
        while (positions_[now] - positions_[older_ + 1] >= 1.0 - MODEL_ROUNDING) ++older_;
        const double gap = positions_[older_ + 1] - positions_[older_];
        return static_cast<double>(older_) + (positions_[now] - 1.0 - positions_[older_]) / gap;
    }

 private:
    double keep_;
    std::vector<double> positions_;
    double speed_ = 0.0;
    double target_ = 0.0;
    double share_ = 0.0;
    double from_ = 0.0;
    size_t older_ = 0;
};

constexpr size_t SETTLED_DELAYS_CHECKED = 2;

// The glide share flushes to exact 0 by then (tail_bounds, from 1 at the one-pole's fall per frame); one delay later
// every frame around the read point was recorded at the exact target speed, so the read is the T9a integer read.
size_t exactAgainAfterJump(float toMs) {
    const double frames = asDouble(fx::delay::TIME_GLIDE_MS) * fx::test::SAMPLE_RATE_HZ_DOUBLE / MS_PER_SECOND;
    const double fall = std::exp(std::log(WITHIN_ONE_PERCENT) / frames);
    return fx::test::withTailMargin(fx::test::framesToFallBelow(1.0, fall, 1)) + expectedDelayFrames(toMs);
}

// A TIME change at a block start, a steady stretch after the first repeat.
constexpr float STEADY_BEFORE_JUMP_SECONDS = 0.5f;
constexpr size_t BLOCK = fx::audio::BLOCK_FRAMES;
size_t jumpFrameAfter(float fromMs) {
    return (expectedDelayFrames(fromMs) + framesOf(STEADY_BEFORE_JUMP_SECONDS) + BLOCK) / BLOCK * BLOCK;
}

// A steady tone through a delay at `fromMs` that jumps to `toMs`: FEEDBACK 0, so the output is the sent tone read at
// the tape's read point.
Signal toneThroughATimeJump(float hz, float fromMs, float toMs, size_t frames) {
    DelayWithMemory rig;
    atUnity(rig.delay);
    rig.delay.setDelayMs(fromMs);
    const size_t fade = framesOf(TONE_FADE_IN_SECONDS);
    const Signal tone = fx::test::sineBurst(frames, hz, TONE_LEVEL, 0, frames + fade, fade);
    return throughDelayWithAChange(rig.delay, tone, jumpFrameAfter(fromMs),
                                   [toMs](TapeDelay& d) { d.setDelayMs(toMs); });
}

// The model's read point of every frame of a run with that jump (NaN before the first).
std::vector<double> modelReadPoints(float fromMs, float toMs, size_t frames) {
    ModelTape model(expectedDelayFrames(fromMs));
    std::vector<double> points(frames, std::numeric_limits<double>::quiet_NaN());
    for (size_t n = 0; n < frames; ++n) {
        if (n == jumpFrameAfter(fromMs)) model.setDelay(expectedDelayFrames(toMs));
        if (const std::optional<double> point = model.next()) points[n] = *point;
    }
    return points;
}

// fMax is the highest tone the output may hold times CLICK_FMAX_PER_TONE, as the click detector's rule says.
void assertNoClickAt(const Signal& output, double highestToneHz) {
    const fx::test::ClickReport report =
        fx::test::detectClicks(output, static_cast<float>(highestToneHz) * fx::test::CLICK_FMAX_PER_TONE);
    if (report.found)
        failWith("click at frame %zu, worst ratio %.2f", report.firstFrame, asDouble(report.worstRatio));
}

// ---- T9b criterion 7: the pitch of the repeats follows the tape.

// A repeat's pitch is the tone's times the speed of the read point: over a window, (m(end) - m(start)) / window. The
// tone for a jump to a shorter time stays low enough that its highest pitch (up to the delay ratio, 30) is well below
// Nyquist; the one for a jump to a longer time high enough that its lowest pitch (down to 1 / 30) still has crossings
// in every window.
constexpr float PITCH_TONE_TO_SHORTER_HZ = 220.0f;
constexpr float PITCH_TONE_TO_LONGER_HZ = 4000.0f;
constexpr float PITCH_WINDOW_SECONDS = 0.04f;
// Where the pitch is steady within a window, the zero-crossing estimate and the model agree within 0.4 % (measured);
// a missing glide (the pitch staying at the tone, or jumping by the delay ratio) is off by tens of percent.
constexpr double PITCH_MODEL_TOLERANCE = 0.01;
// The tape's bound: a repeat is never faster than the ratio of the two delays, or 1 when the time gets longer.
constexpr double PITCH_BOUND_TOLERANCE = 0.01;

// The zero-crossing estimate spans its window from the first to the last rising crossing, so it may leave out up to one
// period at each end. Where the pitch moves within the window (by a factor of up to 18 in the first 40 ms of a glide to
// the shortest time), that moves the estimate by up to the share left out times the pitch change across the window.
double crossingsAllowanceHz(float hz, const std::vector<double>& points, size_t start, size_t window) {
    const double rateAtStart = points[start + 1] - points[start];
    const double rateAtEnd = points[start + window] - points[start + window - 1];
    const double framesLeftOut = fx::test::SAMPLE_RATE_HZ_DOUBLE / (asDouble(hz) * rateAtStart) +
                                 fx::test::SAMPLE_RATE_HZ_DOUBLE / (asDouble(hz) * rateAtEnd);
    return asDouble(hz) * std::fabs(rateAtEnd - rateAtStart) * framesLeftOut / static_cast<double>(window);
}

void assertPitchFollowsTheTape(float hz, float fromMs, float toMs) {
    const size_t jump = jumpFrameAfter(fromMs);
    const size_t frames = jump + exactAgainAfterJump(toMs);
    const Signal output = toneThroughATimeJump(hz, fromMs, toMs, frames);
    const std::vector<double> points = modelReadPoints(fromMs, toMs, frames);
    const size_t window = framesOf(PITCH_WINDOW_SECONDS);
    const double bound =
        asDouble(hz) * std::max(1.0, asDouble(fromMs) / asDouble(toMs)) * (1.0 + PITCH_BOUND_TOLERANCE);
    for (size_t start = jump; start + window < frames; start += window) {
        const std::optional<float> pitch = fx::test::pitchHz(fx::test::slice(output, start, window));
        if (!pitch) failWith("%.0f -> %.0f ms: no pitch at frame %zu", asDouble(fromMs), asDouble(toMs), start);
        const double expected = asDouble(hz) * (points[start + window] - points[start]) / static_cast<double>(window);
        const double allowance = PITCH_MODEL_TOLERANCE * expected + crossingsAllowanceHz(hz, points, start, window);
        const double error = std::fabs(asDouble(*pitch) - expected);
        if (error > allowance)
            failWith("%.0f -> %.0f ms: pitch %.1f Hz at frame %zu, the tape gives %.1f Hz", asDouble(fromMs),
                     asDouble(toMs), asDouble(*pitch), start, expected);
        if (asDouble(*pitch) > bound)
            failWith("%.0f -> %.0f ms: pitch %.1f Hz at frame %zu, above the tape's %.1f Hz", asDouble(fromMs),
                     asDouble(toMs), asDouble(*pitch), start, bound);
    }
}

void testAfterAJumpToAShorterTimeThePitchOfTheRepeatsFollowsTheTape() {
    assertPitchFollowsTheTape(PITCH_TONE_TO_SHORTER_HZ, fx::delay::TIME_AT_KNOB_MAX_MS, fx::delay::TIME_AT_KNOB_MIN_MS);
}

void testAfterAJumpToALongerTimeThePitchOfTheRepeatsFollowsTheTape() {
    assertPitchFollowsTheTape(PITCH_TONE_TO_LONGER_HZ, fx::delay::TIME_AT_KNOB_MIN_MS, fx::delay::TIME_AT_KNOB_MAX_MS);
}

// ---- T9b criterion 8: a new delay takes its first time at once; a TIME change before the first repeat glides.

constexpr float BEFORE_THE_FIRST_REPEAT_SECONDS = 0.25f;
// The model's read point is within MODEL_TOLERANCE_FRAMES of the head's (level 3); a read moved by that much along the
// straight line between two frames moves by at most that times the largest step between frames of what was sent.
constexpr double MODEL_TOLERANCE_FRAMES = 0.05;

double largestStepBetweenFrames(const Signal& signal) {
    double largest = 0.0;
    for (size_t n = 1; n < signal.size(); ++n)
        largest = std::max(largest, std::fabs(asDouble(signal[n]) - asDouble(signal[n - 1])));
    return largest;
}

void testANewDelayTakesItsFirstTimeAtOnce() {
    for (float delayMs : {fx::delay::TIME_AT_KNOB_MIN_MS, fx::delay::TIME_AT_KNOB_MAX_MS}) {
        DelayWithMemory rig;
        atUnity(rig.delay);
        rig.delay.setDelayMs(delayMs);
        const Signal output = throughDelay(rig.delay, fx::test::impulse(expectedDelayFrames(delayMs) + TAIL_FRAMES, 0));
        const std::optional<size_t> arrival = fx::test::firstArrival(output, 0.0f);
        TEST_ASSERT_TRUE_MESSAGE(arrival.has_value(), "the impulse never came out");
        TEST_ASSERT_EQUAL_size_t(expectedDelayFrames(delayMs), *arrival);
    }
}

// The impulse is recorded at the speed of the first time; TIME changes before it reaches the read head, and it arrives
// when the tape since it reaches L, as in the model: every frame of the run is the sent impulse read at the model's
// read point.
void testATimeChangeBeforeTheFirstRepeatMovesItWhereTheTapeTakesIt() {
    const float fromMs = fx::delay::TIME_AT_KNOB_MAX_MS;
    const float toMs = fx::delay::TIME_AT_KNOB_MIN_MS;
    const size_t change = framesOf(BEFORE_THE_FIRST_REPEAT_SECONDS) / BLOCK * BLOCK;
    const size_t frames = expectedDelayFrames(fromMs) + TAIL_FRAMES;
    const Signal input = fx::test::impulse(frames, IMPULSE_FRAME, FULL_SCALE);
    DelayWithMemory rig;
    atUnity(rig.delay);
    rig.delay.setDelayMs(fromMs);
    const Signal output = throughDelayWithAChange(rig.delay, input, change, [&](TapeDelay& d) { d.setDelayMs(toMs); });

    ModelTape model(expectedDelayFrames(fromMs));
    const Signal sent = sentIntoTheLine(input, UNITY_GAIN);
    const double readTolerance = MODEL_TOLERANCE_FRAMES * largestStepBetweenFrames(sent);
    std::optional<size_t> modelArrival;
    for (size_t n = 0; n < frames; ++n) {
        if (n == change) model.setDelay(expectedDelayFrames(toMs));
        const std::optional<double> point = model.next();
        double expected = 0.0;
        if (point) {
            const size_t older = static_cast<size_t>(std::floor(*point));
            const double fraction = *point - static_cast<double>(older);
            expected = asDouble(sent[older]) + fraction * (asDouble(sent[older + 1]) - asDouble(sent[older]));
            if (!modelArrival && *point >= static_cast<double>(IMPULSE_FRAME)) modelArrival = n;
        }
        if (std::fabs(asDouble(output[n]) - expected) > readTolerance)
            failWith("frame %zu: %.4f, the tape gives %.4f", n, asDouble(output[n]), expected);
    }
    TEST_ASSERT_TRUE_MESSAGE(modelArrival.has_value(), "the model's repeat never arrived");
    TEST_ASSERT_TRUE_MESSAGE(*modelArrival < IMPULSE_FRAME + expectedDelayFrames(fromMs), "the change came too late");
    // Nothing before the frame before the model's arrival, the repeat on it.
    const std::optional<size_t> arrival = fx::test::firstArrival(output, 0.0f);
    TEST_ASSERT_TRUE_MESSAGE(arrival.has_value(), "the impulse never came out");
    if (*arrival + 1 < *modelArrival || *arrival > *modelArrival)
        failWith("the repeat arrives at frame %zu, the tape since the voice reaches L at frame %zu", *arrival,
                 *modelArrival);
    TEST_ASSERT_TRUE_MESSAGE(output[*modelArrival] != 0.0f, "no repeat where the tape since the voice reaches L");
}

// A tone that starts with the box: TIME changes before its first repeat, which then starts gliding, without a click.
void testATimeChangeBeforeTheFirstRepeatMakesNoClick() {
    const float fromMs = fx::delay::TIME_AT_KNOB_MAX_MS;
    const float toMs = fx::delay::TIME_AT_KNOB_MIN_MS;
    const size_t change = framesOf(BEFORE_THE_FIRST_REPEAT_SECONDS) / BLOCK * BLOCK;
    const size_t frames = expectedDelayFrames(fromMs) + framesOf(JUMP_RUN_SECONDS);
    DelayWithMemory rig;
    atUnity(rig.delay);
    rig.delay.setDelayMs(fromMs);
    const Signal output = throughDelayWithAChange(rig.delay, toneLongEnoughFor(frames), change,
                                                  [&](TapeDelay& d) { d.setDelayMs(toMs); });
    TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(output) > 0.0f, "no repeat");
    assertNoClickAt(output, asDouble(VOICE_HZ) * asDouble(fromMs) / asDouble(toMs));
}

// ---- T9b criterion 9: TIME jumps make no click.

// The repeats of a steady 220 Hz tone through the jump, the glide and a settled stretch.
Signal toneThroughAJumpOfTime(float fromMs, float toMs) {
    const size_t frames = jumpFrameAfter(fromMs) + exactAgainAfterJump(toMs);
    return toneThroughATimeJump(VOICE_HZ, fromMs, toMs, frames);
}

// fMax: the tone times the largest pitch ratio the tape can apply (the delay ratio, or 1 when the time gets longer).
double clickBoundHz(float fromMs, float toMs) {
    return asDouble(VOICE_HZ) * std::max(1.0, asDouble(fromMs) / asDouble(toMs));
}

void testTimeJumpingToTheLongestMakesNoClick() {
    const float fromMs = fx::delay::TIME_AT_KNOB_MIN_MS;
    const float toMs = fx::delay::TIME_AT_KNOB_MAX_MS;
    assertNoClickAt(toneThroughAJumpOfTime(fromMs, toMs), clickBoundHz(fromMs, toMs));
}

void testTimeJumpingToTheShortestMakesNoClick() {
    const float fromMs = fx::delay::TIME_AT_KNOB_MAX_MS;
    const float toMs = fx::delay::TIME_AT_KNOB_MIN_MS;
    assertNoClickAt(toneThroughAJumpOfTime(fromMs, toMs), clickBoundHz(fromMs, toMs));
}

// A delay ratio of 1.2, so fMax stays low (528 Hz at most) and the detector bites: a step of the delay fails here.
constexpr float SMALL_JUMP_FROM_MS = 200.0f;
constexpr float SMALL_JUMP_TO_MS = 240.0f;

void testASmallTimeJumpMakesNoClickEitherWay() {
    assertNoClickAt(toneThroughAJumpOfTime(SMALL_JUMP_FROM_MS, SMALL_JUMP_TO_MS),
                    clickBoundHz(SMALL_JUMP_FROM_MS, SMALL_JUMP_TO_MS));
    assertNoClickAt(toneThroughAJumpOfTime(SMALL_JUMP_TO_MS, SMALL_JUMP_FROM_MS),
                    clickBoundHz(SMALL_JUMP_TO_MS, SMALL_JUMP_FROM_MS));
}

// ---- T9b criterion 10: once settled after a glide, the repeat is the integer read of T9a, sample for sample.

void assertSettledRepeatIsTheVoiceDelayedInWholeFrames(float fromMs, float toMs) {
    const size_t jump = jumpFrameAfter(fromMs);
    const size_t settled = jump + exactAgainAfterJump(toMs);
    const size_t frames = settled + SETTLED_DELAYS_CHECKED * expectedDelayFrames(toMs);
    DelayWithMemory rig;
    rig.delay.setSendGain(HALF_SEND);
    rig.delay.setLevel(UNITY_GAIN);
    rig.delay.setFeedback(0.0f);
    rig.delay.setDelayMs(fromMs);
    const Signal voice = fx::test::whiteNoise(frames, FULL_SCALE, NOISE_SEED);
    const Signal output = throughDelayWithAChange(rig.delay, voice, jump, [&](TapeDelay& d) { d.setDelayMs(toMs); });

    const Signal expected = delayedBy(sentIntoTheLine(voice, HALF_SEND), expectedDelayFrames(toMs));
    assertSameSamples(fx::test::slice(expected, settled, frames - settled),
                      fx::test::slice(output, settled, frames - settled));
}

void testOnceSettledAfterAGlideTheRepeatIsTheVoiceDelayedInWholeFrames() {
    assertSettledRepeatIsTheVoiceDelayedInWholeFrames(fx::delay::TIME_AT_KNOB_MAX_MS, fx::delay::TIME_AT_KNOB_MIN_MS);
    assertSettledRepeatIsTheVoiceDelayedInWholeFrames(fx::delay::TIME_AT_KNOB_MIN_MS, fx::delay::TIME_AT_KNOB_MAX_MS);
}

// ---- T9b criterion 11: a TIME glide in the middle of a SONG tail still ends in exact zeros, output and memory.

// A glide to the longest time a few passes into the tail of a burst at the shortest. The bound takes every pass at the
// longest delay; the interpolation is a convex mix of two frames, so a pass never rises above its frames.
constexpr size_t PASSES_BEFORE_THE_GLIDE = 5;

void testASongTailWithATimeGlideInItEndsInExactZeros() {
    const float fromMs = fx::delay::TIME_AT_KNOB_MIN_MS;
    const float toMs = fx::delay::TIME_AT_KNOB_MAX_MS;
    DelayWithMemory rig;
    atUnity(rig.delay);
    rig.delay.setFeedback(SONG_FEEDBACK_MAX);
    rig.delay.setDelayMs(fromMs);
    const size_t longest = std::max(expectedDelayFrames(fromMs), expectedDelayFrames(toMs));
    const size_t burst = framesOf(BURST_SECONDS);
    const Signal input = burstAt(BURST_HZ, BURST_LEVEL, BURST_START + burst);
    const size_t change = (input.size() + PASSES_BEFORE_THE_GLIDE * expectedDelayFrames(fromMs)) / BLOCK * BLOCK;
    const double peakBound = asDouble(BURST_LEVEL) * LOOP_TRANSIENT_ALLOWANCE / (1.0 - asDouble(SONG_FEEDBACK_MAX));
    const size_t passesFrames = fx::test::framesToFallBelow(peakBound, asDouble(SONG_FEEDBACK_MAX), longest);
    const size_t outputZeroFrom = change + exactAgainAfterJump(toMs) + fx::test::withTailMargin(passesFrames);
    const size_t cellsZeroFrom = outputZeroFrom + fx::dsp::DelayLine::framesToHold(rig.memory.size());
    const size_t quietToStop =
        rig.memory.size() + longest + fx::test::onePoleFramesToExactZero(fx::delay::DELAY_LOOP_HIGHPASS_HZ, peakBound);

    std::optional<size_t> lastNonZero;
    size_t frame = 0;
    for (; frame < cellsZeroFrom; ++frame) {
        if (frame == change) rig.delay.setDelayMs(toMs);
        const float output = rig.delay.process(frame < input.size() ? input[frame] : 0.0f);
        if (output != 0.0f && std::fabs(output) < std::numeric_limits<float>::min())
            failWith("a denormal %.3g at frame %zu", asDouble(output), frame);
        if (!(output == 0.0f)) lastNonZero = frame;
        const size_t quietSince = lastNonZero ? *lastNonZero + 1 : 0;
        if (frame >= change && frame + 1 - quietSince >= quietToStop) break;
    }
    TEST_ASSERT_TRUE_MESSAGE(lastNonZero.has_value(), "no repeats at all");
    TEST_ASSERT_TRUE_MESSAGE(*lastNonZero > change + expectedDelayFrames(toMs), "the tail ended before the glide");
    if (*lastNonZero >= outputZeroFrom)
        failWith("output not exact 0 from frame %zu: non-zero at %zu", outputZeroFrom, *lastNonZero);
    for (size_t cell = 0; cell < rig.memory.size(); ++cell) {
        if (!(rig.memory[cell] == 0.0f))
            failWith("cell %zu is %.3g at frame %zu", cell, asDouble(rig.memory[cell]), frame);
    }
}

static_assert(!std::is_copy_constructible_v<TapeDelay>, "two delays must never share one buffer");
static_assert(!std::is_copy_assignable_v<TapeDelay>, "two delays must never share one buffer");
}  // namespace

void runTapeDelayTests() {
    // Before the others: an overrun would corrupt the memory they use.
    RUN_TEST(testWithTooLittleMemoryTheDelayIsTheLongestTheMemoryHoldsAndStaysInsideIt);
    RUN_TEST(testWithEnoughMemoryAnImpulseComesOutAfterTheDelayTimeInWholeFrames);
    RUN_TEST(testWithNoMemoryTheDelayGivesSilence);
    RUN_TEST(testWithNoTapePositionsTheDelayGivesSilence);
    RUN_TEST(testBeforeAnyDelayTimeIsSetTheDelayGivesNoDirectSound);
    RUN_TEST(testATimeOfZeroFramesOrNoTimeAtAllGivesTheShortestDelayNotDirectSound);
    RUN_TEST(testWithFeedbackZeroTheRepeatIsTheSentVoiceDelayedOnce);
    RUN_TEST(testTheLoopNeverRaisesAFrequencyAboveTheFeedback);
    RUN_TEST(testTheLoopGainFollowsTheLoopFilters);
    RUN_TEST(testWithFeedbackAboveOneTheLoopClipBoundsTheLevel);
    RUN_TEST(testAFeedbackJumpIsSmoothedWithoutAClick);
    RUN_TEST(testASendJumpIsSmoothedWithoutAClick);
    RUN_TEST(testALevelJumpIsSmoothedWithoutAClick);
    RUN_TEST(testSendToZeroEndsInExactZeros);
    RUN_TEST(testLevelToZeroEndsInExactZeros);
    RUN_TEST(testTheSendCutsTheLowEnd);
    RUN_TEST(testFeedbackAboveTheChaosMaximumGivesTheMaximum);
    RUN_TEST(testNegativeOrMissingFeedbackGivesNoFeedback);
    RUN_TEST(testASendAboveFullGivesTheFullSend);
    RUN_TEST(testANegativeOrMissingSendGivesNoSend);
    RUN_TEST(testALevelAboveTheMaximumGivesTheMaximum);
    RUN_TEST(testANegativeOrMissingLevelGivesNoLevel);
    RUN_TEST(testAfterANanSendBlockAValidSendGivesFiniteOutput);
    RUN_TEST(testAfterANanLevelBlockAValidLevelGivesFiniteOutput);
    RUN_TEST(testAtTheSongMaximumTheLoopEndsInExactZerosAtTheShortestDelay);
    RUN_TEST(testAtTheSongMaximumTheLoopEndsInExactZerosAtTheLongestDelay);
    RUN_TEST(testANewDelayTakesItsFirstSettingsAtOnce);
    RUN_TEST(testAfterAJumpToAShorterTimeThePitchOfTheRepeatsFollowsTheTape);
    RUN_TEST(testAfterAJumpToALongerTimeThePitchOfTheRepeatsFollowsTheTape);
    RUN_TEST(testANewDelayTakesItsFirstTimeAtOnce);
    RUN_TEST(testATimeChangeBeforeTheFirstRepeatMovesItWhereTheTapeTakesIt);
    RUN_TEST(testATimeChangeBeforeTheFirstRepeatMakesNoClick);
    RUN_TEST(testTimeJumpingToTheLongestMakesNoClick);
    RUN_TEST(testTimeJumpingToTheShortestMakesNoClick);
    RUN_TEST(testASmallTimeJumpMakesNoClickEitherWay);
    RUN_TEST(testOnceSettledAfterAGlideTheRepeatIsTheVoiceDelayedInWholeFrames);
    RUN_TEST(testASongTailWithATimeGlideInItEndsInExactZeros);
}
