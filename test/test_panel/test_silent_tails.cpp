#include <unity.h>

#include <cmath>
#include <cstddef>

#include "analyzers.h"
#include "audio_signal.h"
#include "fx_config.h"
#include "instruments.h"
#include "panel/panel_state.h"
#include "panel/panel_voicing.h"
#include "render_target.h"
#include "tail_bounds.h"
#include "targets.h"

using fx::panel::PanelState;
using fx::test::Signal;

namespace {
constexpr float FULL_SEND = 1.0f;
constexpr float TAIL_TIME = 0.6f;
constexpr float FULL_LEVEL = 1.0f;
constexpr float FULL_TONE = 1.0f;
constexpr float FULL_SPACE = 1.0f;
constexpr float VOWEL_SECONDS = 2.0f;
constexpr float VOWEL_HZ = 220.0f;
constexpr float VOWEL_LEVEL = 0.5f;
// After the time limit the output must stay exactly 0 for this long.
constexpr float STAYS_SILENT_SECONDS = 5.0f;
constexpr double MS_PER_SECOND = 1000.0;
// TONE never boosts any frequency, but a sample peak can still grow: input - amount * lowpass has an impulse
// response summing to 1 + amount (1 - 2 G), at most 2. The one-pole state bound below stays the input peak.
constexpr double TONE_PEAK_GAIN_BOUND = 2.0;
// The send high-pass (input minus a one-pole low-pass) has an impulse response summing in magnitude to 2 (1 - G) < 2.
constexpr double SEND_HIGHPASS_PEAK_GAIN_BOUND = 2.0;

PanelState tailPanel() {
    PanelState panel;
    panel.send = FULL_SEND;
    panel.time = TAIL_TIME;
    panel.level = FULL_LEVEL;
    panel.tone = FULL_TONE;
    panel.space = FULL_SPACE;
    return panel;
}

// The delay the panel asks for, in frames, so the test follows the TIME curve whatever it is.
size_t tailDelayFrames() {
    const double delayMs = static_cast<double>(fx::panel::parametersFor(tailPanel()).delayMs);
    return static_cast<size_t>(std::lround(delayMs * fx::test::SAMPLE_RATE_HZ_DOUBLE / MS_PER_SECOND));
}

// From the end of the voice: the send high-pass ends its tail (from at most SEND times the voice peak; FEEDBACK 0, so
// nothing goes round the loop), the last repeat leaves the delay after the TIME delay, the repeat TONE filter ends its
// tail (its slowest corner, TONE_AT_KNOB_MIN_HZ, bounds it; the voice filter's ended earlier), and from then on the
// plate gets exact zeros. Its input is the repeat, at most SEND times the voice peak times
// SEND_HIGHPASS_PEAK_GAIN_BOUND (LEVEL 1 never boosts) times TONE_PEAK_GAIN_BOUND, plus the voice through TONE, at most
// the voice peak times the same bound.
// SPACE 1 gives PLATE_DECAY_AT_SPACE_MAX_S.
size_t framesToExactZeroAfterTheVoice(double voicePeak) {
    const double sentPeak = static_cast<double>(FULL_SEND) * voicePeak;
    const double repeatPeak = SEND_HIGHPASS_PEAK_GAIN_BOUND * sentPeak;
    const double plateInputPeak = TONE_PEAK_GAIN_BOUND * (repeatPeak + voicePeak);
    const size_t decayFrames =
        fx::test::onePoleFramesToExactZero(fx::delay::SEND_HIGHPASS_HZ, sentPeak) +
        fx::test::onePoleFramesToExactZero(fx::tone::TONE_AT_KNOB_MIN_HZ, repeatPeak) +
        fx::test::plateFramesToExactZero(static_cast<double>(fx::plate::PLATE_DECAY_AT_SPACE_MAX_S), plateInputPeak);
    return tailDelayFrames() + fx::test::withTailMargin(decayFrames);
}

struct TailRun {
    Signal output;
    size_t zeroFrom;
};

TailRun vowelThenSilence() {
    Signal input = fx::test::vowel(fx::test::framesFor(VOWEL_SECONDS), VOWEL_HZ, VOWEL_LEVEL);
    const size_t voiceEnd = input.size();
    const size_t zeroFrom = voiceEnd + framesToExactZeroAfterTheVoice(static_cast<double>(fx::test::peak(input)));
    input.resize(zeroFrom + fx::test::framesFor(STAYS_SILENT_SECONDS), 0.0f);
    fx::test::BoxTarget box;
    return {fx::test::processInBlocks(box, input, tailPanel()), zeroFrom};
}

// About 25 s through the whole box: both tests read the same run, made once. It is const, so no test can change
// what the other sees.
const TailRun& theTailRun() {
    static const TailRun run = vowelThenSilence();
    return run;
}

void testAfterTheVoiceStopsTheBoxEndsInExactZeros() {
    const TailRun& run = theTailRun();
    for (size_t n = run.zeroFrom; n < run.output.size(); ++n) {
        TEST_ASSERT_TRUE_MESSAGE(run.output[n] == 0.0f, "not exactly 0");
    }
}

void testNoOutputSampleOfTheTailIsADenormal() { TEST_ASSERT_FALSE(fx::test::containsSubnormal(theTailRun().output)); }
}  // namespace

void runSilentTailsTests() {
    RUN_TEST(testAfterTheVoiceStopsTheBoxEndsInExactZeros);
    RUN_TEST(testNoOutputSampleOfTheTailIsADenormal);
}
