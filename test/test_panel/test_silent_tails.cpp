#include <unity.h>

#include <cmath>
#include <cstddef>

#include "analyzers.h"
#include "audio_signal.h"
#include "fx_config.h"
#include "instruments.h"
#include "panel/panel_state.h"
#include "render_target.h"
#include "tail_bounds.h"
#include "targets.h"

using fx::panel::PanelState;
using fx::test::Signal;

namespace {
constexpr float FULL_SEND = 1.0f;
constexpr float TAIL_TIME = 0.6f;
constexpr float FULL_FOCUS = 1.0f;
constexpr float FULL_SPACE = 1.0f;
constexpr float VOWEL_SECONDS = 2.0f;
constexpr float VOWEL_HZ = 220.0f;
constexpr float VOWEL_LEVEL = 0.5f;
// After the time limit the output must stay exactly 0 for this long.
constexpr float STAYS_SILENT_SECONDS = 5.0f;
constexpr double MS_PER_SECOND = 1000.0;

PanelState tailPanel() {
    PanelState panel;
    panel.send = FULL_SEND;
    panel.time = TAIL_TIME;
    panel.filter = 0.0f;
    panel.focus = FULL_FOCUS;
    panel.space = FULL_SPACE;
    return panel;
}

// The straight-line TIME mapping, computed independently of the core: 920 ms at TIME 0.6.
size_t delayFramesAt(float time) {
    const double atMin = static_cast<double>(fx::delay::TIME_AT_KNOB_MIN_MS);
    const double atMax = static_cast<double>(fx::delay::TIME_AT_KNOB_MAX_MS);
    const double delayMs = atMin + static_cast<double>(time) * (atMax - atMin);
    return static_cast<size_t>(std::lround(delayMs * fx::test::SAMPLE_RATE_HZ_DOUBLE / MS_PER_SECOND));
}

// From the end of the voice: the last repeat leaves the delay after the TIME delay, the repeat filter (FILTER 0) ends
// its tail (the voice filter's ended earlier), and from then on the plate gets exact zeros. Its input is the
// filtered repeat, at most SEND times the voice peak, plus the filtered voice, at most the voice peak (a low-pass
// never exceeds its input peak). SPACE 1 gives PLATE_DECAY_AT_SPACE_MAX_S.
size_t framesToExactZeroAfterTheVoice(double voicePeak) {
    const double repeatPeak = static_cast<double>(FULL_SEND) * voicePeak;
    const double plateInputPeak = repeatPeak + voicePeak;
    const size_t decayFrames =
        fx::test::onePoleFramesToExactZero(fx::filter::FILTER_AT_KNOB_MIN_HZ, repeatPeak) +
        fx::test::plateFramesToExactZero(static_cast<double>(fx::plate::PLATE_DECAY_AT_SPACE_MAX_S), plateInputPeak);
    return delayFramesAt(TAIL_TIME) + fx::test::withTailMargin(decayFrames);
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
