#include <unity.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "audio_signal.h"
#include "dsp/flush_to_zero.h"
#include "dsp/one_pole_highpass.h"
#include "fx_config.h"
#include "generators.h"
#include "panel/panel_state.h"
#include "panel/panel_voicing.h"
#include "render_target.h"
#include "targets.h"

using fx::delay::TIME_AT_KNOB_MAX_MS;
using fx::delay::TIME_AT_KNOB_MIN_MS;
using fx::panel::PanelState;
using fx::test::Signal;

namespace {
// The loudest level the output stage passes unchanged, so the repeat can be compared sample for sample.
// It follows the limiter's threshold when that is tuned.
constexpr float TEST_LEVEL_BELOW_LIMITER = fx::output::OUTPUT_LIMITER_THRESHOLD;
// The send high-pass can raise a sample peak of noise: its impulse response sums in magnitude to 2 (1 - G) < 2. Noise
// at the threshold over this stays below the threshold after it.
constexpr float SEND_HIGHPASS_PEAK_GAIN_BOUND = 2.0f;
constexpr float FULL_SCALE = 1.0f;
constexpr size_t IMPULSE_FRAME = 1000;
// Render after the repeat, so a second or a late repeat would show up.
constexpr float AFTER_REPEAT_SECONDS = 0.5f;
constexpr float FULL_SEND = 1.0f;
constexpr float HALF_SEND = 0.5f;
constexpr float QUARTER_TIME = 0.25f;
// The TIME knob is a speed: the delay is shortest with it turned all the way up.
constexpr float SHORTEST_TIME = 1.0f;
constexpr float NOISE_SECONDS = 1.0f;
constexpr uint32_t NOISE_SEED = 17;

// The exponential TIME mapping, computed independently of the core, in double.
double delayMsAt(float time) {
    const double atMin = static_cast<double>(TIME_AT_KNOB_MAX_MS);  // the knob is a speed: long at 0
    const double atMax = static_cast<double>(TIME_AT_KNOB_MIN_MS);
    return atMin * std::pow(atMax / atMin, static_cast<double>(time));
}

size_t delayFramesAt(float time) {
    return static_cast<size_t>(std::lround(delayMsAt(time) * fx::test::SAMPLE_RATE_HZ_DOUBLE / 1000.0));
}

PanelState panelWith(float send, float time) {
    PanelState panel;
    panel.send = send;
    panel.time = time;
    panel.feedback = 0.0f;
    panel.level = 1.0f;
    panel.space = 0.0f;
    return panel;
}

// What the delay line holds of the voice: the send gain, then the send high-pass (which takes about
// 2 pi SEND_HIGHPASS_HZ / fs of an impulse's first sample and leaves a small negative tail), flushed as the line does.
// FEEDBACK 0 and LEVEL 1, so the repeat is exactly this, delayed.
Signal sentIntoTheDelay(const Signal& voice, float send) {
    fx::dsp::OnePoleHighpass sendHighpass;
    sendHighpass.setCornerHz(fx::delay::SEND_HIGHPASS_HZ);
    Signal sent;
    sent.reserve(voice.size());
    for (float sample : voice) sent.push_back(fx::dsp::flushToZero(sendHighpass.process(send * sample)));
    return sent;
}

Signal delayedBy(const Signal& signal, size_t frames) {
    Signal delayed(signal.size(), 0.0f);
    for (size_t n = frames; n < signal.size(); ++n) delayed[n] = signal[n - frames];
    return delayed;
}

Signal throughNewBox(const Signal& input, const PanelState& panel) {
    fx::test::BoxTarget box{fx::effects::TapeCharacter::none()};
    return fx::test::processInBlocks(box, input, panel);
}

// Exact equality, sample for sample; NaN never equals anything.
void assertSameSamples(const Signal& expected, const Signal& actual) {
    TEST_ASSERT_EQUAL_size_t(expected.size(), actual.size());
    for (size_t n = 0; n < expected.size(); ++n) {
        if (actual[n] == expected[n]) continue;
        char message[64];
        std::snprintf(message, sizeof message, "first difference at frame %zu", n);
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(expected[n], actual[n], message);
        TEST_FAIL_MESSAGE(message);
    }
}

void assertOneRepeatOfAnImpulse(float send, float time) {
    const size_t repeatFrame = IMPULSE_FRAME + delayFramesAt(time);
    const size_t frames = repeatFrame + fx::test::framesFor(AFTER_REPEAT_SECONDS);
    const Signal voice = fx::test::impulse(frames, IMPULSE_FRAME, TEST_LEVEL_BELOW_LIMITER);

    const Signal wet = throughNewBox(voice, panelWith(send, time));
    // Nothing before the repeat, and the repeat on its frame: the arrival stays exact.
    for (size_t n = 0; n < repeatFrame; ++n) TEST_ASSERT_TRUE_MESSAGE(wet[n] == 0.0f, "something before the repeat");
    TEST_ASSERT_TRUE_MESSAGE(wet[repeatFrame] != 0.0f, "no repeat on its frame");
    assertSameSamples(delayedBy(sentIntoTheDelay(voice, fx::panel::sendCurveFor(send)), delayFramesAt(time)), wet);
}

Signal noiseAt(float level) { return fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), level, NOISE_SEED); }

void testWithTimeAtZeroTheVoiceComesBackOnceAfterTheShortestTime() {
    assertOneRepeatOfAnImpulse(FULL_SEND, SHORTEST_TIME);
}

void testWithTimeAtOneTheVoiceComesBackOnceAfterTheLongestTime() {
    assertOneRepeatOfAnImpulse(FULL_SEND, 1.0f);
}

void testWithTimeAtAQuarterTheVoiceComesBackOnTheExponentialCurveBetweenTheEnds() {
    assertOneRepeatOfAnImpulse(FULL_SEND, QUARTER_TIME);
}

void testTheRepeatFollowsSend() {
    assertOneRepeatOfAnImpulse(HALF_SEND, SHORTEST_TIME);
}

void testNothingOfTheVoiceComesOutBeforeTheRepeat() {
    const Signal wet = throughNewBox(noiseAt(FULL_SCALE), panelWith(FULL_SEND, SHORTEST_TIME));
    const size_t delayFrames = delayFramesAt(SHORTEST_TIME);

    for (size_t n = 0; n < delayFrames; ++n) TEST_ASSERT_TRUE_MESSAGE(wet[n] == 0.0f, "direct sound before the repeat");
}

void testTheRepeatIsTheVoiceDelayedSampleForSample() {
    const Signal voice = noiseAt(TEST_LEVEL_BELOW_LIMITER / SEND_HIGHPASS_PEAK_GAIN_BOUND);
    assertSameSamples(delayedBy(sentIntoTheDelay(voice, FULL_SEND), delayFramesAt(SHORTEST_TIME)),
                      throughNewBox(voice, panelWith(FULL_SEND, SHORTEST_TIME)));
}
}  // namespace

void runFirstRepeatTests() {
    RUN_TEST(testWithTimeAtZeroTheVoiceComesBackOnceAfterTheShortestTime);
    RUN_TEST(testWithTimeAtOneTheVoiceComesBackOnceAfterTheLongestTime);
    RUN_TEST(testWithTimeAtAQuarterTheVoiceComesBackOnTheExponentialCurveBetweenTheEnds);
    RUN_TEST(testTheRepeatFollowsSend);
    RUN_TEST(testNothingOfTheVoiceComesOutBeforeTheRepeat);
    RUN_TEST(testTheRepeatIsTheVoiceDelayedSampleForSample);
}
