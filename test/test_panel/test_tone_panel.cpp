// What the musician expects of the TONE knob, as tests on the whole box. TONE is a high-pass that is flat at the
// minimum, cuts more of the low end when turned up, never boosts, and makes no click while turning. It acts on the
// repeats (after LEVEL) and on the voice on its way into the reverb. The corner itself is not measured here.
#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <functional>

#include "analyzers.h"
#include "audio_signal.h"
#include "click_detector.h"
#include "fx_config.h"
#include "generators.h"
#include "effects/tone_filter.h"
#include "panel/panel_state.h"
#include "panel/panel_voicing.h"
#include "render_target.h"
#include "targets.h"
#include "tone_measuring.h"

using namespace tone_measuring;

namespace {
using LevelAt = float (*)(float hz, float tone);

constexpr float PROBE_HZ[] = {50.0f, 100.0f, 220.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f};
constexpr float LOW_PROBE_HZ[] = {100.0f, 220.0f};
constexpr float STEP_PROBE_HZ[] = {100.0f};
// 5 kHz is nearer the TONE corner than 10 kHz, so it is the stricter probe.
constexpr float HIGH_PROBE_HZ[] = {5000.0f, 10000.0f};

// A delay of unity gain should not colour the voice; half a dB is well under what an ear notices on a steady tone.
constexpr float FLAT_TOLERANCE_DB = 0.5f;
// The repeats also pass the send's high-pass (SEND_HIGHPASS_HZ), which is not TONE; from here up it no longer cuts
// audibly.
constexpr float FLAT_FROM_HZ = 1000.0f;
// The reverb's own response cannot be removed, so "nothing is cut at 0" is shown as no step between 0 and a hair above.
constexpr float TINY_TONE = 0.02f;
constexpr float TINY_TONE_MAX_CHANGE_DB = 1.0f;
// Each step of the knob must be audible as a step: 0.3 dB is a clear margin over the measurement error.
constexpr float MONOTONIC_STEP_MIN_DB = 0.3f;
constexpr float TONE_STEPS[] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f};
constexpr size_t STEP_COUNT = sizeof TONE_STEPS / sizeof TONE_STEPS[0];
constexpr size_t HALF_TONE_STEP = 2;
constexpr size_t FULL_TONE_STEP = STEP_COUNT - 1;
static_assert(TONE_STEPS[HALF_TONE_STEP] == 0.5f && TONE_STEPS[FULL_TONE_STEP] == 1.0f,
              "the steps the total cut names");
// The steps alone could add up to little, so at 100 Hz the knob must cut this much in all. The real ToneFilter
// measures -7.0 dB at TONE 0.5 and -52 dB at TONE 1: 4 dB and 37 dB of margin.
constexpr float TOTAL_CUT_PROBE_HZ = 100.0f;
constexpr float HALF_TONE_MIN_CUT_DB = 3.0f;
constexpr float FULL_TONE_MIN_CUT_DB = 15.0f;
constexpr float TONES_THAT_MUST_NOT_BOOST[] = {0.0f, 0.1f, 0.25f, 0.5f, 0.75f, 0.9f, 1.0f};
// The resonance (2026-12-19) lifts the region of the corner in the middle of the knob, by this much at most; near the
// ends of the knob it is gone.
constexpr float RESONANCE_MAX_BOOST_DB = 5.5f;
constexpr float RESONANCE_MIN_PEAK_DB = 2.0f;
constexpr float KNOB_END_MARGIN = 0.05f;
constexpr float NO_RESONANCE_AT_THE_ENDS_DB = 0.5f;
constexpr size_t RESONANCE_KNOB_STEPS = 40;
constexpr float RESONANCE_PEAK_FROM_KNOB = 0.25f;
constexpr float RESONANCE_PEAK_TO_KNOB = 0.85f;
constexpr float RESONANCE_SINE_SECONDS = 1.0f;
constexpr double RESONANCE_IMPULSE_SECONDS = 1.5;
// An RMS over a finite time has this much error on a steady sine.
constexpr float NO_BOOST_TOLERANCE_DB = 0.1f;
// The plate is linear, so the ratio to TONE 0 isolates the filter; its own spread of level in a steady sine is wider.
constexpr float NO_BOOST_REVERB_TOLERANCE_DB = 0.5f;
constexpr float TONES_FOR_SAME_KNOB[] = {0.25f, 0.5f, 1.0f};
// Same design, same setting; the allowance covers the reverb's spread of level in a steady sine.
constexpr float SAME_KNOB_MAX_DIFFERENCE_DB = 2.0f;

// The jump has to act at all, or "no click" says nothing.
constexpr float JUMP_MIN_DB = 3.0f;
// The reverb has settled at the old level before the jump, so the level before it is a steady one.
constexpr float JUMP_AT_SECONDS = REVERB_SETTLE_SECONDS;
// Long enough after the jump for the reverb to settle at the new level.
constexpr float JUMP_RUN_SECONDS = 5.5f;
// Start after the reverb has settled, like the jump.
constexpr float ALTERNATING_FROM_SECONDS = REVERB_SETTLE_SECONDS;
// A second is some 690 blocks of alternating: plenty to show a click, short enough to keep the test quick.
constexpr float ALTERNATING_SECONDS = 1.0f;
// The alternating second, then the time for the output to be measured at its end.
constexpr float ALTERNATING_RUN_SECONDS = ALTERNATING_FROM_SECONDS + ALTERNATING_SECONDS + MEASURED_SECONDS;
// An alternating knob averages out to a mid setting; its output still has to differ from a knob held at 0 by this
// share of the held level.
constexpr float ALTERNATING_MIN_DIFFERENCE_SHARE = 0.1f;

void failWith(const char* what, float hz, float value) {
    char message[128];
    std::snprintf(message, sizeof message, "%s at %.0f Hz: %.2f dB", what, static_cast<double>(hz),
                  static_cast<double>(value));
    TEST_FAIL_MESSAGE(message);
}

void assertWithin(const char* what, float hz, float valueDb, float limitDb) {
    if (!(std::fabs(valueDb) <= limitDb)) failWith(what, hz, valueDb);
}

void assertAtMost(const char* what, float hz, float valueDb, float limitDb) {
    if (valueDb > limitDb) failWith(what, hz, valueDb);
}

float changeDb(LevelAt levelAt, float hz, float tone) { return dbOf(levelAt(hz, tone) / levelAt(hz, KNOB_MIN)); }

float repeatGainDb(float hz, float tone) {
    return dbOf(repeatLevelAt(hz, tone) / lastRms(steadySine(REPEATS_RUN_SECONDS, hz, SINE_LEVEL)));
}

// The resonance (2026-12-19) lifts the region of the corner, which sweeps over 220 Hz in the middle of the knob, so a
// step there may raise 220 Hz a little: a step must cut at 100 Hz, below the corner of every position the knob has
// resonance at.
void assertEachStepCutsMore(const char* what, LevelAt levelAt) {
    for (const float hz : STEP_PROBE_HZ) {
        float before = levelAt(hz, TONE_STEPS[0]);
        for (size_t step = 1; step < STEP_COUNT; ++step) {
            const float now = levelAt(hz, TONE_STEPS[step]);
            const float stepDb = dbOf(now / before);
            if (!(stepDb <= -MONOTONIC_STEP_MIN_DB)) failWith(what, hz, stepDb);
            before = now;
        }
    }
}

void assertTotalCutAtLeast(const char* what, LevelAt levelAt, float tone, float cutDb) {
    const float flat = levelAt(TOTAL_CUT_PROBE_HZ, KNOB_MIN);
    TEST_ASSERT_TRUE_MESSAGE(flat > KNOB_MIN, "nothing to cut");
    const float changeDb = dbOf(levelAt(TOTAL_CUT_PROBE_HZ, tone) / flat);
    if (!(changeDb <= -cutDb)) failWith(what, TOTAL_CUT_PROBE_HZ, changeDb);
}

void assertTotalCut(const char* what, LevelAt levelAt) {
    assertTotalCutAtLeast(what, levelAt, TONE_STEPS[HALF_TONE_STEP], HALF_TONE_MIN_CUT_DB);
    assertTotalCutAtLeast(what, levelAt, TONE_STEPS[FULL_TONE_STEP], FULL_TONE_MIN_CUT_DB);
}

void assertHighsStay(const char* what, LevelAt levelAt) {
    for (const float hz : HIGH_PROBE_HZ)
        assertWithin(what, hz, changeDb(levelAt, hz, KNOB_MAX), HIGHS_MAX_CHANGE_DB);
}

void assertAllFinite(const Signal& output) {
    for (const float sample : output) TEST_ASSERT_TRUE_MESSAGE(std::isfinite(sample), "NaN or Inf in the output");
}

// TONE follows `toneAt(startFrame)`, which is only called once per block, as the panel arrives.
Signal playWithToneOver(const PanelState& base, float seconds, const std::function<float(size_t)>& toneAt) {
    fx::test::BoxTarget box{fx::effects::TapeCharacter::none()};
    return fx::test::processInBlocks(
        box, steadySine(seconds, VOICE_HZ, VOICE_LEVEL), [&](size_t start) {
            PanelState panel = base;
            panel.tone = toneAt(start);
            return panel;
        });
}

size_t nextBlockBoundary(float seconds) {
    const size_t block = fx::audio::BLOCK_FRAMES;
    return (framesOf(seconds) + block - 1) / block * block;
}

void assertNoClick(const Signal& output, const char* what) {
    assertAllFinite(output);
    const fx::test::ClickReport report = fx::test::detectClicks(output, VOICE_HZ * fx::test::CLICK_FMAX_PER_TONE);
    char message[96];
    std::snprintf(message, sizeof message, "click at %s, frame %zu", what, report.firstFrame);
    TEST_ASSERT_FALSE_MESSAGE(report.found, message);
}

void assertJumpActed(const Signal& output, size_t jumpFrame) {
    const size_t window = framesOf(MEASURED_SECONDS);
    const float before = fx::test::rms(fx::test::slice(output, jumpFrame - window, window));
    TEST_ASSERT_TRUE_MESSAGE(before > 0.0f && lastRms(output) > 0.0f, "silence around the jump");
    const float changeDb = std::fabs(dbOf(lastRms(output) / before));
    if (changeDb < JUMP_MIN_DB) failWith("jump changed the level too little", VOICE_HZ, changeDb);
}

void assertToneJumpIsClickFree(const PanelState& base, float from, float to, const char* what) {
    const size_t jumpFrame = nextBlockBoundary(JUMP_AT_SECONDS);
    const Signal output =
        playWithToneOver(base, JUMP_RUN_SECONDS, [&](size_t start) { return start < jumpFrame ? from : to; });
    assertJumpActed(output, jumpFrame);
    assertNoClick(output, what);
}

bool isOddBlock(size_t startFrame) { return (startFrame / fx::audio::BLOCK_FRAMES) % 2 == 1; }

void assertAlternatingToneIsClickFree(const PanelState& base, const char* what) {
    const size_t from = nextBlockBoundary(ALTERNATING_FROM_SECONDS);
    const size_t until = from + framesOf(ALTERNATING_SECONDS);
    const Signal alternating = playWithToneOver(base, ALTERNATING_RUN_SECONDS, [&](size_t start) {
        const bool alternate = start >= from && start < until;
        return alternate && isOddBlock(start) ? KNOB_MAX : KNOB_MIN;
    });
    const Signal held = playWithToneOver(base, ALTERNATING_RUN_SECONDS, [](size_t) { return KNOB_MIN; });
    const size_t window = framesOf(ALTERNATING_SECONDS);
    Signal difference(window);
    for (size_t i = 0; i < window; ++i) difference[i] = alternating[from + i] - held[from + i];
    TEST_ASSERT_TRUE_MESSAGE(fx::test::rms(difference) > ALTERNATING_MIN_DIFFERENCE_SHARE * fx::test::rms(held),
                             "alternating TONE changed nothing");
    assertNoClick(alternating, what);
}

void testToneAtMinimumLeavesTheRepeatsFlat() {
    for (const float hz : PROBE_HZ) {
        if (hz < FLAT_FROM_HZ) continue;
        assertWithin("repeats at TONE 0", hz, repeatGainDb(hz, KNOB_MIN), FLAT_TOLERANCE_DB);
    }
}

void testToneAtMinimumCutsNothingFromTheRepeats() {
    for (const float hz : PROBE_HZ)
        assertWithin("repeats, TONE 0 to 0.02", hz, dbOf(repeatLevelAt(hz, TINY_TONE) / repeatLevelAt(hz, KNOB_MIN)),
                     TINY_TONE_MAX_CHANGE_DB);
}

void testToneAtMinimumLeavesTheVoiceIntoTheReverbFlat() {
    for (const float hz : PROBE_HZ)
        assertWithin("reverb input, TONE 0 to 0.02", hz,
                     dbOf(reverbLevelAt(hz, TINY_TONE) / reverbLevelAt(hz, KNOB_MIN)), TINY_TONE_MAX_CHANGE_DB);
}

void testEachStepOfToneCutsMoreLowEndFromTheRepeats() {
    assertEachStepCutsMore("repeats step", repeatLevelAt);
    assertTotalCut("repeats total cut", repeatLevelAt);
}

void testEachStepOfToneCutsMoreLowEndFromTheVoiceIntoTheReverb() {
    assertEachStepCutsMore("reverb step", reverbLevelAt);
    assertTotalCut("reverb total cut", reverbLevelAt);
}

void testToneKeepsTheHighsOfTheRepeats() { assertHighsStay("repeats highs", repeatLevelAt); }

void testToneKeepsTheHighsOfTheReverb() { assertHighsStay("reverb highs", reverbLevelAt); }

void testNoToneSettingBoostsTheRepeatsMoreThanTheResonance() {
    for (const float tone : TONES_THAT_MUST_NOT_BOOST)
        for (const float hz : PROBE_HZ)
            assertAtMost("repeats boosted", hz, repeatGainDb(hz, tone), RESONANCE_MAX_BOOST_DB);
}

void testNoToneSettingBoostsTheVoiceIntoTheReverbMoreThanTheResonance() {
    for (const float hz : PROBE_HZ)
        for (const float tone : TONES_THAT_MUST_NOT_BOOST)
            assertAtMost("reverb boosted", hz, changeDb(reverbLevelAt, hz, tone),
                         RESONANCE_MAX_BOOST_DB + NO_BOOST_REVERB_TOLERANCE_DB);
}

// The filter as the knob sets it, run on its own: the gain of a sine at the corner of that knob position.
float toneGainAtTheCornerDb(float tone) {
    PanelState panel;
    panel.tone = tone;
    const fx::effects::FxParameters parameters = fx::panel::parametersFor(panel);
    const Signal input = steadySine(RESONANCE_SINE_SECONDS, parameters.toneHz, SINE_LEVEL);
    fx::effects::ToneFilter filter;
    filter.set(parameters.toneHz, parameters.toneAmount, parameters.toneResonance);
    Signal output;
    for (size_t n = 0; n < input.size(); ++n) output.push_back(filter.process(input[n]));
    return dbOf(lastRms(output) / lastRms(input));
}

void testTheResonancePeaksInTheMiddleOfTheKnobAndIsGoneAtItsEnds() {
    float peakDb = 0.0f;
    for (size_t step = 0; step <= RESONANCE_KNOB_STEPS; ++step) {
        const float tone = static_cast<float>(step) / static_cast<float>(RESONANCE_KNOB_STEPS);
        const float gainDb = toneGainAtTheCornerDb(tone);
        if (tone >= RESONANCE_PEAK_FROM_KNOB && tone <= RESONANCE_PEAK_TO_KNOB) peakDb = std::max(peakDb, gainDb);
        if (gainDb > RESONANCE_MAX_BOOST_DB) failWith("the corner is boosted too much", tone, gainDb);
        if (tone <= KNOB_END_MARGIN || tone >= 1.0f - KNOB_END_MARGIN)
            if (gainDb > NO_RESONANCE_AT_THE_ENDS_DB) failWith("the corner is boosted near an end of the knob", tone, gainDb);
    }
    if (peakDb < RESONANCE_MIN_PEAK_DB) failWith("the resonance peak in the middle of the knob is too small", 0.0f, peakDb);
}

// The most a sample peak can grow through TONE is the sum of the absolute values of its impulse response; the bound
// in the configuration has to cover it at every position of the knob.
void testNoKnobPositionGrowsASamplePeakBeyondTheBound() {
    for (size_t step = 0; step <= RESONANCE_KNOB_STEPS; ++step) {
        PanelState panel;
        panel.tone = static_cast<float>(step) / static_cast<float>(RESONANCE_KNOB_STEPS);
        const fx::effects::FxParameters parameters = fx::panel::parametersFor(panel);
        fx::effects::ToneFilter filter;
        filter.set(parameters.toneHz, parameters.toneAmount, parameters.toneResonance);
        double sum = 0.0;
        const size_t frames = framesOf(static_cast<float>(RESONANCE_IMPULSE_SECONDS));
        for (size_t n = 0; n < frames; ++n) sum += std::fabs(static_cast<double>(filter.process(n == 0 ? 1.0f : 0.0f)));
        if (sum > static_cast<double>(fx::tone::TONE_PEAK_GAIN_BOUND))
            failWith("the impulse response of TONE sums above the peak bound", panel.tone, static_cast<float>(sum));
    }
}

void testBothFiltersFollowTheSameKnob() {
    for (const float hz : LOW_PROBE_HZ)
        for (const float tone : TONES_FOR_SAME_KNOB) {
            const float difference = changeDb(repeatLevelAt, hz, tone) - changeDb(reverbLevelAt, hz, tone);
            assertWithin("repeats and reverb differ", hz, difference, SAME_KNOB_MAX_DIFFERENCE_DB);
        }
}

void testTurningToneUpAtOnceMakesNoClickInRepeats() {
    assertToneJumpIsClickFree(repeatsOnly(KNOB_MIN), KNOB_MIN, KNOB_MAX, "repeats, TONE 0 to 1");
}

void testTurningToneDownAtOnceMakesNoClickInRepeats() {
    assertToneJumpIsClickFree(repeatsOnly(KNOB_MIN), KNOB_MAX, KNOB_MIN, "repeats, TONE 1 to 0");
}

void testToneAlternatingEveryBlockMakesNoClickInRepeats() {
    assertAlternatingToneIsClickFree(repeatsOnly(KNOB_MIN), "repeats, TONE alternating");
}

void testTurningToneUpAtOnceMakesNoClickInReverb() {
    assertToneJumpIsClickFree(reverbOnly(KNOB_MIN), KNOB_MIN, KNOB_MAX, "reverb, TONE 0 to 1");
}

void testTurningToneDownAtOnceMakesNoClickInReverb() {
    assertToneJumpIsClickFree(reverbOnly(KNOB_MIN), KNOB_MAX, KNOB_MIN, "reverb, TONE 1 to 0");
}

void testToneAlternatingEveryBlockMakesNoClickInReverb() {
    assertAlternatingToneIsClickFree(reverbOnly(KNOB_MIN), "reverb, TONE alternating");
}
}  // namespace

void runTonePanelTests() {
    RUN_TEST(testToneAtMinimumLeavesTheRepeatsFlat);
    RUN_TEST(testToneAtMinimumCutsNothingFromTheRepeats);
    RUN_TEST(testToneAtMinimumLeavesTheVoiceIntoTheReverbFlat);
    RUN_TEST(testEachStepOfToneCutsMoreLowEndFromTheRepeats);
    RUN_TEST(testEachStepOfToneCutsMoreLowEndFromTheVoiceIntoTheReverb);
    RUN_TEST(testToneKeepsTheHighsOfTheRepeats);
    RUN_TEST(testToneKeepsTheHighsOfTheReverb);
    RUN_TEST(testNoToneSettingBoostsTheRepeatsMoreThanTheResonance);
    RUN_TEST(testNoToneSettingBoostsTheVoiceIntoTheReverbMoreThanTheResonance);
    RUN_TEST(testTheResonancePeaksInTheMiddleOfTheKnobAndIsGoneAtItsEnds);
    RUN_TEST(testNoKnobPositionGrowsASamplePeakBeyondTheBound);
    RUN_TEST(testBothFiltersFollowTheSameKnob);
    RUN_TEST(testTurningToneUpAtOnceMakesNoClickInRepeats);
    RUN_TEST(testTurningToneDownAtOnceMakesNoClickInRepeats);
    RUN_TEST(testToneAlternatingEveryBlockMakesNoClickInRepeats);
    RUN_TEST(testTurningToneUpAtOnceMakesNoClickInReverb);
    RUN_TEST(testTurningToneDownAtOnceMakesNoClickInReverb);
    RUN_TEST(testToneAlternatingEveryBlockMakesNoClickInReverb);
}
