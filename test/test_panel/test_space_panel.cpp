// What the musician expects of the SPACE knob, as tests on the whole box. SPACE at 0 adds nothing, turning it up makes
// the reverb louder and longer, the delay repeats stay as they are, at the top the tail dies out under the output
// ceiling, and moving the knob makes no click. Tests the rough plate cannot meet wait for the final plate (T15).
#include <unity.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>

#include "analyzers.h"
#include "audio_signal.h"
#include "click_detector.h"
#include "fx_config.h"
#include "generators.h"
#include "instruments.h"
#include "panel/panel_state.h"
#include "pending.h"
#include "render_target.h"
#include "tail_bounds.h"
#include "targets.h"
#include "tone_measuring.h"

using namespace tone_measuring;

namespace {
constexpr float SPACE_STEPS[] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f};
constexpr size_t STEP_COUNT = sizeof SPACE_STEPS / sizeof SPACE_STEPS[0];

// Each step of the knob must be audible as a louder reverb: 0.5 dB is above the spread of a steady sine's RMS.
constexpr float LOUDER_STEP_MIN_DB = 0.5f;

// The burst that is left to ring out, then the time for the longest tail to fall far enough to be measured.
constexpr float BURST_SECONDS = 0.3f;
constexpr float TAIL_RUN_SECONDS = 8.0f;
// Assumption, not a measured threshold: a step of the knob should make the tail at least 3 % longer, so the steps are
// clearly separate from the measurement's own spread.
constexpr float LONGER_STEP_MIN_SHARE = 0.03f;
// The knob means seconds: the measured T60 at the top is the configured one within this share. The tail is fitted
// between -5 and -35 dB, where a comb plate's decay is not a straight line.
constexpr float DECAY_VS_CONFIG_TOLERANCE = 0.25f;

// A repeat: SEND full, TIME at the top, LEVEL full, TONE 0, FEEDBACK 0, and an impulse for a voice.
constexpr float IMPULSE_LEVEL = 0.1f;
constexpr float REPEAT_RUN_SECONDS = 2.0f;
// The repeat's own peak is a narrow spike; the window is far shorter than the shortest plate comb, so the plate's
// answer to the repeat is not in it.
constexpr float REPEAT_WINDOW_MS = 5.0f;
// The plate's tail from the impulse is looked at just before the repeat, as long as the window below.
constexpr float TAIL_BEFORE_REPEAT_MS = 100.0f;
// The test only means something if the plate's own tail at the repeat is this far below the repeat.
constexpr float TAIL_BELOW_REPEAT_MIN_DB = 30.0f;
// The repeat is the same sound at any SPACE; half a dB is well under what an ear notices.
constexpr float REPEAT_TOLERANCE_DB = 0.5f;

constexpr float LOUD_VOICE_SECONDS = 2.0f;
constexpr float LOUD_NOISE_SECONDS = 0.5f;
constexpr uint32_t NOISE_SEED = 14;
constexpr float FULL_SCALE = 1.0f;
constexpr float VOWEL_AT_CEILING_LEVEL = 0.9f;
// A DC offset this small is below -60 dBFS, inaudible and harmless to the speaker.
constexpr float DC_MAX = 0.001f;
// Exact zeros are checked over this much silence after the bound, so a late wake-up shows.
constexpr float EXTRA_SILENCE_SECONDS = 1.0f;
constexpr float NOISE_BURST_SECONDS = 0.3f;
constexpr float VOWEL_TAIL_TEST_SECONDS = 1.0f;
constexpr float FULL_SCALE_HZ[] = {100.0f, 1000.0f};

// The jump has to act at all, or "no click" says nothing.
constexpr float JUMP_MIN_DB = 3.0f;
constexpr float JUMP_AT_SECONDS = REVERB_SETTLE_SECONDS;
constexpr float JUMP_RUN_SECONDS = 5.5f;
constexpr float ALTERNATING_SECONDS = 1.0f;
constexpr float ALTERNATING_RUN_SECONDS = REVERB_SETTLE_SECONDS + ALTERNATING_SECONDS + MEASURED_SECONDS;
constexpr float ALTERNATING_MIN_DIFFERENCE_SHARE = 0.1f;
constexpr float MIDDLE_SPACE = 0.5f;
constexpr float PEDAL_UP = fx::panel::PEDAL_UNPLUGGED;
constexpr float PEDAL_DOWN = 0.0f;

PanelState panelWith(float send, float space, float tone = KNOB_MIN) {
    PanelState panel;
    panel.send = send;
    panel.space = space;
    panel.tone = tone;
    return panel;
}


PanelState repeatAt(float space) {
    PanelState panel = panelWith(KNOB_MAX, space);
    panel.time = KNOB_MAX;
    panel.level = KNOB_MAX;
    return panel;
}

void assertAllFinite(const Signal& output) {
    TEST_ASSERT_FALSE_MESSAGE(fx::test::containsNanOrInf(output), "NaN or Inf in the output");
}

void failWithValue(const char* what, float value) {
    char message[128];
    std::snprintf(message, sizeof message, "%s: %.3f", what, static_cast<double>(value));
    TEST_FAIL_MESSAGE(message);
}

void assertExactZeros(const Signal& output, size_t from, const char* what) {
    for (size_t frame = from; frame < output.size(); ++frame)
        if (output[frame] != 0.0f) {
            char message[96];
            std::snprintf(message, sizeof message, "%s: not 0 at frame %zu (%.3g)", what, frame,
                          static_cast<double>(output[frame]));
            TEST_FAIL_MESSAGE(message);
        }
}

// ---- SPACE 0 ----

Signal loudVowel() { return fx::test::vowel(framesOf(LOUD_VOICE_SECONDS), VOICE_HZ, VOICE_LEVEL); }
Signal loudNoise() { return fx::test::whiteNoise(framesOf(LOUD_NOISE_SECONDS), FULL_SCALE, NOISE_SEED); }

void assertBoxIsSilent(const Signal& voice, const PanelState& panel, const char* what) {
    assertExactZeros(play(voice, panel), 0, what);
}

PanelState noReverbPanel(float tone, float pedal) {
    PanelState panel = panelWith(KNOB_MIN, KNOB_MIN, tone);
    panel.pedal = pedal;
    return panel;
}

// ---- level and length ----

Signal burstThenSilence(float seconds) {
    const size_t frames = framesOf(seconds);
    return fx::test::sineBurst(frames, VOICE_HZ, SINE_LEVEL, 0, framesOf(BURST_SECONDS), 0);
}

// The tail after the burst: its decay time is T60 from the energy decay curve, so it is in seconds at any depth.
float tailSecondsAt(float space) {
    const Signal output = play(burstThenSilence(TAIL_RUN_SECONDS), reverbOnly(KNOB_MIN, space));
    const size_t from = framesOf(BURST_SECONDS);
    const std::optional<float> decay = fx::test::decayTimeSeconds(fx::test::slice(output, from, output.size() - from));
    TEST_ASSERT_TRUE_MESSAGE(decay.has_value(), "the tail does not fade or is silent");
    return *decay;
}

float reverbLevelAtSpace(float space) {
    const Signal voice = steadySine(REVERB_SETTLE_SECONDS + MEASURED_SECONDS, VOICE_HZ, SINE_LEVEL);
    return lastRms(play(voice, reverbOnly(KNOB_MIN, space)));
}

// ---- repeats ----

Signal impulseVoice() { return fx::test::impulse(framesOf(REPEAT_RUN_SECONDS), 0, IMPULSE_LEVEL); }

size_t repeatFrame() { return framesOf(fx::delay::TIME_AT_KNOB_MAX_MS / 1000.0f); }

float peakNear(const Signal& output, size_t centre, float windowMs) {
    const size_t half = framesOf(windowMs / 1000.0f);
    return fx::test::peak(fx::test::slice(output, centre - half, 2 * half));
}

float repeatPeakAt(float space) {
    return peakNear(play(impulseVoice(), repeatAt(space)), repeatFrame(), REPEAT_WINDOW_MS);
}

// ---- the top of the knob ----

// TONE 0 passes the voice bit for bit, so the plate's input peak is the voice's own.
size_t framesToExactZeroAfterTheVoice(float voicePeak) {
    const double decaySeconds = static_cast<double>(fx::plate::PLATE_DECAY_AT_SPACE_MAX_S);
    return fx::test::withTailMargin(fx::test::plateFramesToExactZero(decaySeconds, static_cast<double>(voicePeak)));
}

Signal voiceThenSilence(Signal voice, float voicePeak) {
    voice.resize(voice.size() + framesToExactZeroAfterTheVoice(voicePeak) + framesOf(EXTRA_SILENCE_SECONDS), 0.0f);
    return voice;
}

Signal noiseBurstThenSilence() {
    return voiceThenSilence(fx::test::whiteNoise(framesOf(NOISE_BURST_SECONDS), FULL_SCALE, NOISE_SEED), FULL_SCALE);
}

Signal vowelThenSilence() {
    return voiceThenSilence(fx::test::vowel(framesOf(VOWEL_TAIL_TEST_SECONDS), VOICE_HZ, VOICE_LEVEL), VOICE_LEVEL);
}

void assertTailEndsInExactZeros(const Signal& voice, size_t voiceFrames, float voicePeak, const char* what) {
    const Signal output = play(voice, reverbOnly(KNOB_MIN));
    assertExactZeros(output, voiceFrames + framesToExactZeroAfterTheVoice(voicePeak), what);
    assertAllFinite(output);
    TEST_ASSERT_FALSE_MESSAGE(fx::test::containsSubnormal(output), "subnormal in the tail");
}

void assertNoDcOffset(const Signal& voice) {
    const float dc = std::fabs(fx::test::dcOffset(play(voice, reverbOnly(KNOB_MIN))));
    if (dc >= DC_MAX) failWithValue("DC offset over the run", dc);
}

void assertUnderCeiling(const Signal& voice, const PanelState& panel, const char* what) {
    const Signal output = play(voice, panel);
    assertAllFinite(output);
    const float outputPeak = fx::test::peak(output);
    char message[96];
    std::snprintf(message, sizeof message, "%s: peak %.4f", what, static_cast<double>(outputPeak));
    TEST_ASSERT_TRUE_MESSAGE(outputPeak <= fx::output::OUTPUT_CEILING, message);
}

void assertUnderCeilingForEveryWetSetting(const Signal& voice, const char* what) {
    const float sends[] = {KNOB_MIN, KNOB_MAX};
    const float tones[] = {KNOB_MIN, KNOB_MAX};
    for (const float send : sends)
        for (const float tone : tones) {
            PanelState panel = panelWith(send, KNOB_MAX, tone);
            panel.level = KNOB_MAX;
            assertUnderCeiling(voice, panel, what);
        }
}

// ---- clicks ----

size_t nextBlockBoundary(float seconds) {
    const size_t block = fx::audio::BLOCK_FRAMES;
    return (framesOf(seconds) + block - 1) / block * block;
}

// SPACE follows `spaceAt(startFrame)`, which is only called once per block, as the panel arrives.
Signal playWithSpaceOver(float seconds, const std::function<float(size_t)>& spaceAt) {
    fx::test::BoxTarget box{fx::effects::TapeCharacter::none()};
    return fx::test::processInBlocks(box, steadySine(seconds, VOICE_HZ, VOICE_LEVEL), [&](size_t start) {
        return reverbOnly(KNOB_MIN, spaceAt(start));
    });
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
    const float after = lastRms(output);
    TEST_ASSERT_TRUE_MESSAGE(before > 0.0f || after > 0.0f, "silence around the jump");
    // From silence, any sound at all is a change.
    const float changeDb = (before > 0.0f && after > 0.0f) ? std::fabs(dbOf(after / before)) : JUMP_MIN_DB;
    if (changeDb < JUMP_MIN_DB) failWithValue("the jump changed the level too little (dB)", changeDb);
}

Signal spaceJump(float from, float to) {
    const size_t jumpFrame = nextBlockBoundary(JUMP_AT_SECONDS);
    return playWithSpaceOver(JUMP_RUN_SECONDS, [=](size_t start) { return start < jumpFrame ? from : to; });
}

void assertSpaceJumpActs(float from, float to) {
    assertJumpActed(spaceJump(from, to), nextBlockBoundary(JUMP_AT_SECONDS));
}

void assertSpaceJumpIsClickFree(float from, float to, const char* what) { assertNoClick(spaceJump(from, to), what); }

bool isOddBlock(size_t startFrame) { return (startFrame / fx::audio::BLOCK_FRAMES) % 2 == 1; }

Signal spaceHeldAt(float space) {
    return playWithSpaceOver(ALTERNATING_RUN_SECONDS, [space](size_t) { return space; });
}

Signal spaceAlternating() {
    const size_t from = nextBlockBoundary(REVERB_SETTLE_SECONDS);
    const size_t until = from + framesOf(ALTERNATING_SECONDS);
    return playWithSpaceOver(ALTERNATING_RUN_SECONDS, [=](size_t start) {
        const bool alternate = start >= from && start < until;
        if (!alternate) return MIDDLE_SPACE;
        return isOddBlock(start) ? KNOB_MAX : KNOB_MIN;
    });
}

// ---- the tests ----

void testSpaceAtMinimumAddsNothingToALoudVowel() {
    assertBoxIsSilent(loudVowel(), noReverbPanel(KNOB_MIN, PEDAL_UP), "vowel, SPACE 0");
}

void testSpaceAtMinimumAddsNothingToLoudNoise() {
    assertBoxIsSilent(loudNoise(), noReverbPanel(KNOB_MIN, PEDAL_UP), "noise, SPACE 0");
}

void testSpaceAtMinimumAddsNothingWithToneUp() {
    assertBoxIsSilent(loudVowel(), noReverbPanel(KNOB_MAX, PEDAL_UP), "vowel, SPACE 0, TONE 1");
    assertBoxIsSilent(loudNoise(), noReverbPanel(KNOB_MAX, PEDAL_UP), "noise, SPACE 0, TONE 1");
}

void testSpaceAtMinimumAddsNothingWithThePedalDown() {
    assertBoxIsSilent(loudVowel(), noReverbPanel(KNOB_MIN, PEDAL_DOWN), "vowel, SPACE 0, pedal 0");
    assertBoxIsSilent(loudNoise(), noReverbPanel(KNOB_MIN, PEDAL_DOWN), "noise, SPACE 0, pedal 0");
}

void testSpaceAtMinimumAddsNothingWithToneUpAndThePedalDown() {
    assertBoxIsSilent(loudVowel(), noReverbPanel(KNOB_MAX, PEDAL_DOWN), "vowel, SPACE 0, TONE 1, pedal 0");
    assertBoxIsSilent(loudNoise(), noReverbPanel(KNOB_MAX, PEDAL_DOWN), "noise, SPACE 0, TONE 1, pedal 0");
}

void testEachStepOfSpaceMakesTheReverbLouder() {
    TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f, reverbLevelAtSpace(SPACE_STEPS[0]), "SPACE 0 is not silent");
    float before = reverbLevelAtSpace(SPACE_STEPS[1]);
    TEST_ASSERT_TRUE_MESSAGE(before > 0.0f, "SPACE 0.25 is silent");
    for (size_t step = 2; step < STEP_COUNT; ++step) {
        const float now = reverbLevelAtSpace(SPACE_STEPS[step]);
        const float stepDb = dbOf(now / before);
        if (stepDb < LOUDER_STEP_MIN_DB) failWithValue("a step of SPACE made it louder by too little (dB)", stepDb);
        before = now;
    }
}

void testEachStepOfSpaceMakesTheReverbLonger() {
    float before = tailSecondsAt(SPACE_STEPS[1]);
    for (size_t step = 2; step < STEP_COUNT; ++step) {
        const float now = tailSecondsAt(SPACE_STEPS[step]);
        if (now < before * (1.0f + LONGER_STEP_MIN_SHARE))
            failWithValue("a step of SPACE made the tail longer by too little (s)", now - before);
        before = now;
    }
}

void testSpaceAtMaximumHasTheConfiguredDecayTime() {
    const float configured = fx::plate::PLATE_DECAY_AT_SPACE_MAX_S;
    const float measured = tailSecondsAt(KNOB_MAX);
    if (std::fabs(measured - configured) > DECAY_VS_CONFIG_TOLERANCE * configured)
        failWithValue("decay time at SPACE 1 differs from PLATE_DECAY_AT_SPACE_MAX_S (s)", measured);
}

void testSpaceDoesNotChangeTheDelayRepeats() {
    const float atZero = repeatPeakAt(KNOB_MIN);
    TEST_ASSERT_TRUE_MESSAGE(atZero > 0.0f, "no repeat at the expected time");
    const float spaces[] = {MIDDLE_SPACE, KNOB_MAX};
    for (const float space : spaces) {
        const float changeDb = dbOf(repeatPeakAt(space) / atZero);
        if (std::fabs(changeDb) > REPEAT_TOLERANCE_DB)
            failWithValue("the first repeat changed with SPACE (dB)", changeDb);
    }
}

// If this fails the plate's own tail is not far enough below the repeat for the test above to mean what it says.
void testPlateTailIsFarBelowTheRepeatAtTheRepeatTime() {
    const Signal output = play(impulseVoice(), repeatAt(KNOB_MAX));
    const size_t beforeRepeat = repeatFrame() - framesOf(REPEAT_WINDOW_MS / 1000.0f);
    const size_t length = framesOf(TAIL_BEFORE_REPEAT_MS / 1000.0f);
    const float tail = fx::test::peak(fx::test::slice(output, beforeRepeat - length, length));
    const float marginDb = dbOf(repeatPeakAt(KNOB_MAX) / tail);
    if (marginDb < TAIL_BELOW_REPEAT_MIN_DB)
        failWithValue("the plate tail is too close to the repeat (dB below)", marginDb);
}

void testSpaceAtMaximumTailEndsInExactZerosWithoutNanOrSubnormalAfterANoiseBurst() {
    assertTailEndsInExactZeros(noiseBurstThenSilence(), framesOf(NOISE_BURST_SECONDS), FULL_SCALE, "noise burst");
}

// A reverb tank can hold DC for as long as its tail: a noise burst's own small mean, gained by a tank that passes DC,
// would sit on the output as an offset long after the burst, which a speaker or the next stage does not want.
void testSpaceAtMaximumLeavesNoDcAfterANoiseBurst() {
    assertNoDcOffset(noiseBurstThenSilence());
}

void testSpaceAtMaximumLeavesNoDcAfterAVowel() { assertNoDcOffset(vowelThenSilence()); }

void testSpaceAtMaximumTailEndsInExactZerosWithoutNanOrSubnormalAfterAVowel() {
    assertTailEndsInExactZeros(vowelThenSilence(), framesOf(VOWEL_TAIL_TEST_SECONDS), VOICE_LEVEL, "vowel");
}

void testSpaceAtMaximumStaysUnderTheCeilingWithFullScaleNoise() {
    const Signal noise = fx::test::whiteNoise(framesOf(LOUD_VOICE_SECONDS), FULL_SCALE, NOISE_SEED);
    assertUnderCeilingForEveryWetSetting(noise, "noise");
}

void testSpaceAtMaximumStaysUnderTheCeilingWithFullScaleSines() {
    for (const float hz : FULL_SCALE_HZ)
        assertUnderCeilingForEveryWetSetting(fx::test::sine(framesOf(LOUD_VOICE_SECONDS), hz, FULL_SCALE), "sine");
}

void testSpaceAtMaximumStaysUnderTheCeilingWithALoudVowel() {
    const Signal vowel = fx::test::vowel(framesOf(LOUD_VOICE_SECONDS), VOICE_HZ, VOWEL_AT_CEILING_LEVEL);
    assertUnderCeilingForEveryWetSetting(vowel, "vowel");
}

void testSpaceJumpingUpActsOnTheReverb() { assertSpaceJumpActs(MIDDLE_SPACE, KNOB_MAX); }

void testSpaceJumpingUpMakesNoClick() {
    FX_PENDING_UNTIL("T15");
    assertSpaceJumpIsClickFree(MIDDLE_SPACE, KNOB_MAX, "SPACE 0.5 to 1");
}

void testSpaceJumpingDownActsOnTheReverb() { assertSpaceJumpActs(KNOB_MAX, MIDDLE_SPACE); }

void testSpaceJumpingDownMakesNoClick() {
    FX_PENDING_UNTIL("T15");
    assertSpaceJumpIsClickFree(KNOB_MAX, MIDDLE_SPACE, "SPACE 1 to 0.5");
}

void testSpaceLeavingZeroWithTheVoiceSoundingActsOnTheReverb() { assertSpaceJumpActs(KNOB_MIN, KNOB_MAX); }

void testSpaceLeavingZeroWithTheVoiceSoundingMakesNoClick() {
    FX_PENDING_UNTIL("T15");
    assertSpaceJumpIsClickFree(KNOB_MIN, KNOB_MAX, "SPACE 0 to 1");
}

void testSpaceAlternatingEveryBlockActsOnTheReverb() {
    const Signal alternating = spaceAlternating();
    const Signal held = spaceHeldAt(MIDDLE_SPACE);
    const size_t from = nextBlockBoundary(REVERB_SETTLE_SECONDS);
    const size_t window = framesOf(ALTERNATING_SECONDS);
    Signal difference(window);
    for (size_t i = 0; i < window; ++i) difference[i] = alternating[from + i] - held[from + i];
    TEST_ASSERT_TRUE_MESSAGE(fx::test::rms(difference) > ALTERNATING_MIN_DIFFERENCE_SHARE * fx::test::rms(held),
                             "alternating SPACE changed nothing");
}

void testSpaceAlternatingEveryBlockMakesNoClick() {
    FX_PENDING_UNTIL("T15");
    assertNoClick(spaceAlternating(), "SPACE alternating");
}
}  // namespace

void runSpacePanelTests() {
    RUN_TEST(testSpaceAtMinimumAddsNothingToALoudVowel);
    RUN_TEST(testSpaceAtMinimumAddsNothingToLoudNoise);
    RUN_TEST(testSpaceAtMinimumAddsNothingWithToneUp);
    RUN_TEST(testSpaceAtMinimumAddsNothingWithThePedalDown);
    RUN_TEST(testSpaceAtMinimumAddsNothingWithToneUpAndThePedalDown);
    RUN_TEST(testEachStepOfSpaceMakesTheReverbLouder);
    RUN_TEST(testEachStepOfSpaceMakesTheReverbLonger);
    RUN_TEST(testSpaceAtMaximumHasTheConfiguredDecayTime);
    RUN_TEST(testSpaceDoesNotChangeTheDelayRepeats);
    RUN_TEST(testPlateTailIsFarBelowTheRepeatAtTheRepeatTime);
    RUN_TEST(testSpaceAtMaximumTailEndsInExactZerosWithoutNanOrSubnormalAfterANoiseBurst);
    RUN_TEST(testSpaceAtMaximumTailEndsInExactZerosWithoutNanOrSubnormalAfterAVowel);
    RUN_TEST(testSpaceAtMaximumLeavesNoDcAfterANoiseBurst);
    RUN_TEST(testSpaceAtMaximumLeavesNoDcAfterAVowel);
    RUN_TEST(testSpaceAtMaximumStaysUnderTheCeilingWithFullScaleNoise);
    RUN_TEST(testSpaceAtMaximumStaysUnderTheCeilingWithFullScaleSines);
    RUN_TEST(testSpaceAtMaximumStaysUnderTheCeilingWithALoudVowel);
    RUN_TEST(testSpaceJumpingUpActsOnTheReverb);
    RUN_TEST(testSpaceJumpingUpMakesNoClick);
    RUN_TEST(testSpaceJumpingDownActsOnTheReverb);
    RUN_TEST(testSpaceJumpingDownMakesNoClick);
    RUN_TEST(testSpaceLeavingZeroWithTheVoiceSoundingActsOnTheReverb);
    RUN_TEST(testSpaceLeavingZeroWithTheVoiceSoundingMakesNoClick);
    RUN_TEST(testSpaceAlternatingEveryBlockActsOnTheReverb);
    RUN_TEST(testSpaceAlternatingEveryBlockMakesNoClick);
}
