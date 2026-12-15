#include <unity.h>

#include <cmath>
#include <cstddef>
#include <cstdio>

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
size_t delayFramesAt(const PanelState& panel) {
    const double delayMs = static_cast<double>(fx::panel::parametersFor(panel).delayMs);
    return static_cast<size_t>(std::lround(delayMs * fx::test::SAMPLE_RATE_HZ_DOUBLE / MS_PER_SECOND));
}

// T9c: wow and flutter slow the tape by up to the depth sum of the configured character, so the last repeat may leave
// up to D / (1 - s) frames after it was recorded, plus a frame of rounding.
size_t configuredWobblingDelayFrames(size_t delayFrames) {
    const fx::effects::TapeCharacter character = fx::effects::TapeCharacter::configured();
    const double depthSum = static_cast<double>(character.wowDepth + character.flutterDepth + character.driftDepth);
    return fx::test::wobblingDelayFrames(delayFrames, depthSum);
}

// From the end of the voice: the send high-pass ends its tail (from at most SEND times the voice peak; FEEDBACK 0, so
// nothing goes round the loop), the last repeat leaves the delay after the TIME delay on the slowest tape, the hiss
// gate releases after it, the repeat TONE filter ends its tail (its slowest corner, TONE_AT_KNOB_MIN_HZ, bounds it; the
// voice filter's ended earlier), and from then on the plate gets exact zeros. Its input is the repeat, at most SEND
// times the voice peak times SEND_HIGHPASS_PEAK_GAIN_BOUND (LEVEL 1 never boosts) plus the hiss, times
// TONE_PEAK_GAIN_BOUND, plus the voice through TONE, at most the voice peak times the same bound.
// SPACE 1 gives PLATE_DECAY_AT_SPACE_MAX_S.
size_t framesToExactZeroAfterTheVoice(double voicePeak) {
    const double sentPeak = static_cast<double>(FULL_SEND) * voicePeak;
    const double repeatPeak = SEND_HIGHPASS_PEAK_GAIN_BOUND * sentPeak + static_cast<double>(fx::delay::HISS_LEVEL_MAX);
    const double plateInputPeak = TONE_PEAK_GAIN_BOUND * (repeatPeak + voicePeak);
    const size_t decayFrames =
        fx::test::onePoleFramesToExactZero(fx::delay::SEND_HIGHPASS_HZ, sentPeak) +
        fx::test::gateReleaseFrames(repeatPeak) +
        fx::test::onePoleFramesToExactZero(fx::tone::TONE_AT_KNOB_MIN_HZ, repeatPeak) +
        fx::test::plateFramesToExactZero(static_cast<double>(fx::plate::PLATE_DECAY_AT_SPACE_MAX_S), plateInputPeak);
    return configuredWobblingDelayFrames(delayFramesAt(tailPanel())) + fx::test::withTailMargin(decayFrames);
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

// ---- T9c criterion 11: a SONG tail at the top of FEEDBACK ends in exact zeros with every hiss placement and curve.

using fx::effects::HissPlacement;
using fx::effects::LoopSaturation;
using fx::effects::TapeCharacter;
constexpr HissPlacement PLACEMENTS[] = {HissPlacement::ReadHead, HissPlacement::Loop};
constexpr LoopSaturation SATURATIONS[] = {LoopSaturation::Knee, LoopSaturation::Cubic, LoopSaturation::RationalTanh};
constexpr float SONG_VOWEL_SECONDS = 1.0f;
constexpr float SHORTEST_TIME = 0.0f;
constexpr float FULL_FEEDBACK = 1.0f;
// Transient overshoot of the loop filters on a sample peak (+20 dB), as in the delay panel tests (T7): the passes fall
// in energy by the loop gain, and a sample peak can sit above that fall by little.
constexpr double LOOP_TRANSIENT_ALLOWANCE = 10.0;
// The output must have been exact 0 this long, beyond a pass, before a run may stop.
constexpr float QUIET_TO_STOP_SECONDS = 2.0f;

// TIME at its shortest, so the tail takes about a minute of audio, not ten.
PanelState songTailPanel() {
    PanelState panel = tailPanel();
    panel.time = SHORTEST_TIME;
    panel.feedback = FULL_FEEDBACK;
    return panel;
}

// The T6a stages with the loop in them: from the end of the voice, the send high-pass's tail; the passes of the loop
// on the slowest tape, from the loop's peak (the loop clip's ceiling plus the sent voice, plus the hiss, with the loop
// filters' overshoot), each at most the SONG maximum times the hiss's share of the loop gain; the gate's release; the
// repeat TONE filter's tail and the plate's.
size_t framesToExactZeroAfterASongTail(double voicePeak, const TapeCharacter& character) {
    const double sentPeak = static_cast<double>(FULL_SEND) * voicePeak * SEND_HIGHPASS_PEAK_GAIN_BOUND;
    const double repeatPeak = static_cast<double>(fx::delay::DELAY_LOOP_CLIP_CEILING) + sentPeak +
                              static_cast<double>(character.hissLevel);
    const double loopPeak = LOOP_TRANSIENT_ALLOWANCE * repeatPeak;
    const double gainPerPass = static_cast<double>(fx::delay::SONG_FEEDBACK_MAX) *
                               (1.0 + static_cast<double>(character.hissLevel / fx::delay::HISS_GATE_FULL_ENVELOPE));
    const double plateInputPeak = TONE_PEAK_GAIN_BOUND * (loopPeak + voicePeak);
    const size_t pass = configuredWobblingDelayFrames(delayFramesAt(songTailPanel()));
    const size_t decayFrames =
        fx::test::onePoleFramesToExactZero(fx::delay::SEND_HIGHPASS_HZ, sentPeak) +
        fx::test::framesToFallBelow(loopPeak, gainPerPass, pass) + pass + fx::test::gateReleaseFrames(loopPeak) +
        fx::test::onePoleFramesToExactZero(fx::tone::TONE_AT_KNOB_MIN_HZ, loopPeak) +
        fx::test::plateFramesToExactZero(static_cast<double>(fx::plate::PLATE_DECAY_AT_SPACE_MAX_S), plateInputPeak);
    return fx::test::withTailMargin(decayFrames);
}

// Streamed block by block, keeping only the last non-zero frame; it stops once the output has been exact 0 for a pass
// and QUIET_TO_STOP_SECONDS (nothing is left in the line or the plate then), or at the bound and that much after it.
void assertASongTailEndsInExactZeros(const TapeCharacter& character) {
    const Signal voice = fx::test::vowel(fx::test::framesFor(SONG_VOWEL_SECONDS), VOWEL_HZ, VOWEL_LEVEL);
    const size_t zeroFrom =
        voice.size() + framesToExactZeroAfterASongTail(static_cast<double>(fx::test::peak(voice)), character);
    const size_t quietToStop =
        configuredWobblingDelayFrames(delayFramesAt(songTailPanel())) + fx::test::framesFor(QUIET_TO_STOP_SECONDS);
    fx::test::BoxTarget box{character};
    const size_t block = fx::audio::BLOCK_FRAMES;
    Signal input(block);
    Signal output(block);
    size_t lastNonZero = 0;
    bool denormal = false;
    for (size_t start = 0; start < zeroFrom + quietToStop; start += block) {
        for (size_t n = 0; n < block; ++n) input[n] = start + n < voice.size() ? voice[start + n] : 0.0f;
        box.setPanel(songTailPanel());
        box.process(input.data(), output.data(), block);
        for (size_t n = 0; n < block; ++n) {
            if (output[n] != 0.0f) lastNonZero = start + n;
            denormal = denormal || fx::test::containsSubnormal(Signal{output[n]});
        }
        if (start > voice.size() && start + block - lastNonZero > quietToStop) break;
    }
    TEST_ASSERT_FALSE_MESSAGE(denormal, "a denormal in the tail");
    TEST_ASSERT_TRUE_MESSAGE(lastNonZero > voice.size(), "no tail at all");
    if (lastNonZero >= zeroFrom) {
        char message[160];
        std::snprintf(message, sizeof message, "placement %d, curve %d: non-zero at frame %zu, bound %zu",
                      static_cast<int>(character.hissPlacement), static_cast<int>(character.saturation), lastNonZero,
                      zeroFrom);
        TEST_FAIL_MESSAGE(message);
    }
}

void testWithEveryHissPlacementAndCurveASongTailOfTheBoxEndsInExactZeros() {
    for (HissPlacement placement : PLACEMENTS)
        for (LoopSaturation saturation : SATURATIONS) {
            TapeCharacter character = TapeCharacter::configured();
            character.hissPlacement = placement;
            character.saturation = saturation;
            assertASongTailEndsInExactZeros(character);
        }
}
}  // namespace

void runSilentTailsTests() {
    RUN_TEST(testAfterTheVoiceStopsTheBoxEndsInExactZeros);
    RUN_TEST(testNoOutputSampleOfTheTailIsADenormal);
    RUN_TEST(testWithEveryHissPlacementAndCurveASongTailOfTheBoxEndsInExactZeros);
}
