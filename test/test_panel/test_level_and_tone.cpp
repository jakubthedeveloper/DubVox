// LEVEL and TONE as the musician meets them on the panel, through the whole box.
// A test marked FX_PENDING_UNTIL names the task that makes it pass; see tasks/README.md.
#include <unity.h>

#include <cmath>
#include <cstddef>
#include <cstdio>

#include "analyzers.h"
#include "audio_signal.h"
#include "click_detector.h"
#include "fx_config.h"
#include "generators.h"
#include "panel/panel_state.h"
#include "pending.h"
#include "render_target.h"
#include "targets.h"

using fx::panel::PanelState;
using fx::test::Signal;

namespace {
constexpr float KNOB_MIN = 0.0f;
constexpr float KNOB_MAX = 1.0f;
constexpr float LOW_HZ = 100.0f;
constexpr float HIGH_HZ = 5000.0f;
constexpr float VOICE_HZ = 220.0f;
// Quiet enough that the output stays below the soft clip knee, so a level compared is a level of the filters alone.
constexpr float SINE_LEVEL = 0.1f;
constexpr float FADE_IN_SECONDS = 0.1f;
constexpr float REPEATS_RUN_SECONDS = 2.0f;
// The plate is steady after this long (its longest decay is under 2 s).
constexpr float REVERB_SETTLE_SECONDS = 3.0f;
constexpr float MEASURED_SECONDS = 0.5f;
constexpr float HALF_TONE = 0.5f;
// Expected with the placeholder at 100 Hz: about -4.8 dB at TONE 0.5 and -26 dB at TONE 1.
constexpr float HALF_TONE_MIN_CUT_DB = 3.0f;
constexpr float FULL_TONE_MIN_CUT_DB = 15.0f;
// Expected with the placeholder at 5 kHz: about -0.7 dB.
constexpr float HIGHS_MAX_CHANGE_DB = 1.5f;
constexpr float DB_PER_AMPLITUDE_DECADE = 20.0f;

constexpr float LEVEL_BEFORE_JUMP = 0.2f;
constexpr float LEVEL_AFTER_JUMP = 0.9f;
constexpr float JUMP_AT_SECONDS = 1.0f;
constexpr float JUMP_RUN_SECONDS = 2.0f;
constexpr float VOICE_LEVEL = 0.5f;
// The jump has to act at all, or "no click" says nothing: the level must at least double.
constexpr double LEVEL_MIN_RATIO_ACROSS_THE_JUMP = 2.0;

size_t framesOf(float seconds) { return fx::test::framesFor(seconds); }

Signal steadySine(float seconds, float hz, float level) {
    const size_t frames = framesOf(seconds);
    const size_t fade = framesOf(FADE_IN_SECONDS);
    return fx::test::sineBurst(frames, hz, level, 0, frames + fade, fade);
}

Signal play(const Signal& input, const PanelState& panel) {
    fx::test::BoxTarget box{fx::effects::TapeCharacter::none()};
    return fx::test::processInBlocks(box, input, panel);
}

float lastRms(const Signal& signal) {
    const size_t frames = framesOf(MEASURED_SECONDS);
    return fx::test::rms(fx::test::slice(signal, signal.size() - frames, frames));
}

float dbOf(float amplitudeRatio) { return DB_PER_AMPLITUDE_DECADE * std::log10(amplitudeRatio); }

PanelState repeatsOnly(float tone) {
    PanelState panel;
    panel.send = KNOB_MAX;
    panel.time = KNOB_MIN;
    panel.level = KNOB_MAX;
    panel.tone = tone;
    return panel;
}

PanelState reverbOnly(float tone) {
    PanelState panel;
    panel.send = KNOB_MIN;
    panel.space = KNOB_MAX;
    panel.tone = tone;
    return panel;
}

float repeatLevelAt(float hz, float tone) {
    return lastRms(play(steadySine(REPEATS_RUN_SECONDS, hz, SINE_LEVEL), repeatsOnly(tone)));
}

float reverbLevelAt(float hz, float tone) {
    return lastRms(play(steadySine(REVERB_SETTLE_SECONDS + MEASURED_SECONDS, hz, SINE_LEVEL), reverbOnly(tone)));
}

void assertCutAtLeast(const char* what, float cutDb, float atTone, float atFlat) {
    TEST_ASSERT_TRUE_MESSAGE(atFlat > KNOB_MIN, "nothing to cut");
    const float changeDb = dbOf(atTone / atFlat);
    if (changeDb <= -cutDb) return;
    char message[96];
    std::snprintf(message, sizeof message, "%s: changed by %.2f dB, wanted at least %.1f dB down", what,
                  static_cast<double>(changeDb), static_cast<double>(cutDb));
    TEST_FAIL_MESSAGE(message);
}

void testTurningToneUpCutsTheLowsOfTheRepeats() {
    const float flat = repeatLevelAt(LOW_HZ, KNOB_MIN);
    assertCutAtLeast("repeats at TONE 0.5", HALF_TONE_MIN_CUT_DB, repeatLevelAt(LOW_HZ, HALF_TONE), flat);
    assertCutAtLeast("repeats at TONE 1", FULL_TONE_MIN_CUT_DB, repeatLevelAt(LOW_HZ, KNOB_MAX), flat);
}

void testTurningToneUpCutsTheLowsOfTheVoiceIntoTheReverb() {
    const float flat = reverbLevelAt(LOW_HZ, KNOB_MIN);
    assertCutAtLeast("reverb at TONE 0.5", HALF_TONE_MIN_CUT_DB, reverbLevelAt(LOW_HZ, HALF_TONE), flat);
    assertCutAtLeast("reverb at TONE 1", FULL_TONE_MIN_CUT_DB, reverbLevelAt(LOW_HZ, KNOB_MAX), flat);
}

void testToneBarelyChangesTheHighs() {
    const float repeatsDb = dbOf(repeatLevelAt(HIGH_HZ, KNOB_MAX) / repeatLevelAt(HIGH_HZ, KNOB_MIN));
    const float reverbDb = dbOf(reverbLevelAt(HIGH_HZ, KNOB_MAX) / reverbLevelAt(HIGH_HZ, KNOB_MIN));
    TEST_ASSERT_TRUE(std::fabs(repeatsDb) < HIGHS_MAX_CHANGE_DB);
    TEST_ASSERT_TRUE(std::fabs(reverbDb) < HIGHS_MAX_CHANGE_DB);
}

void testALevelJumpMakesNoClick() {
    const size_t jumpFrame = (framesOf(JUMP_AT_SECONDS) + fx::audio::BLOCK_FRAMES - 1) / fx::audio::BLOCK_FRAMES *
                             fx::audio::BLOCK_FRAMES;
    PanelState before = repeatsOnly(KNOB_MIN);
    before.level = LEVEL_BEFORE_JUMP;
    PanelState after = before;
    after.level = LEVEL_AFTER_JUMP;
    fx::test::BoxTarget box{fx::effects::TapeCharacter::none()};
    const Signal output = fx::test::processInBlocks(
        box, steadySine(JUMP_RUN_SECONDS, VOICE_HZ, VOICE_LEVEL),
        [&](size_t start) { return start < jumpFrame ? before : after; });

    const size_t window = framesOf(MEASURED_SECONDS);
    const double levelBefore = static_cast<double>(fx::test::rms(fx::test::slice(output, jumpFrame - window, window)));
    const double levelAfter = static_cast<double>(lastRms(output));
    TEST_ASSERT_TRUE_MESSAGE(levelAfter / levelBefore > LEVEL_MIN_RATIO_ACROSS_THE_JUMP,
                             "LEVEL did not change the level");
    const fx::test::ClickReport report = fx::test::detectClicks(output, VOICE_HZ * fx::test::CLICK_FMAX_PER_TONE);
    TEST_ASSERT_FALSE_MESSAGE(report.found, "click at the LEVEL jump");
}
}  // namespace

void runLevelAndToneTests() {
    RUN_TEST(testTurningToneUpCutsTheLowsOfTheRepeats);
    RUN_TEST(testTurningToneUpCutsTheLowsOfTheVoiceIntoTheReverb);
    RUN_TEST(testToneBarelyChangesTheHighs);
    RUN_TEST(testALevelJumpMakesNoClick);
}
