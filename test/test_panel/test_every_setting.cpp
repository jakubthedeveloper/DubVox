#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "click_detector.h"
#include "corner_panels.h"
#include "effects/tape_character.h"
#include "failure_messages.h"
#include "fx_config.h"
#include "generators.h"
#include "panel/panel_state.h"
#include "panel/panel_voicing.h"
#include "render_target.h"
#include "streamed_run.h"
#include "tail_bounds.h"
#include "tail_pieces.h"
#include "targets.h"

// T16: the promise of the panel as tests. Every setting of the knobs, the pedal and the switch, and every jump between
// settings, keeps the box under its output ceiling, free of NaN, Inf and DC, without clicks, and its tails end.

using fx::panel::DelayMode;
using fx::panel::PanelState;
using fx::test::PanelForFrame;
using fx::test::Signal;
using fx::test_panel::ALL_CORNER_COUNT;
using fx::test_panel::cornerPanel;
using fx::test_panel::assertEndedInExactZerosBefore;
using fx::test_panel::EXACT_ZERO_CHECK_SECONDS;
using fx::test_panel::framesOfMs;
using fx::test_panel::LOOP_TRANSIENT_ALLOWANCE;
using fx::test_panel::StreamedRun;
using fx::test_panel::StreamPlan;
using fx::test_panel::streamThroughNewBox;
using fx::test_panel::TONE_PEAK_GAIN_BOUND;

namespace {
constexpr size_t BLOCK = fx::audio::BLOCK_FRAMES;
constexpr float FULL_SCALE = 1.0f;
constexpr float KNOB_MIN = 0.0f;
constexpr float KNOB_MAX = 1.0f;

Signal throughTheConfiguredBox(const Signal& input, const PanelForFrame& panelAt) {
    fx::test::BoxTarget box;
    return fx::test::processInBlocks(box, input, panelAt);
}

Signal throughTheConfiguredBox(const Signal& input, const PanelState& panel) {
    fx::test::BoxTarget box;
    return fx::test::processInBlocks(box, input, panel);
}

size_t blockAligned(size_t frame) { return (frame + BLOCK - 1) / BLOCK * BLOCK; }

std::string describe(const PanelState& panel) {
    char text[160];
    std::snprintf(text, sizeof text, "SEND %g TIME %g FEEDBACK %g LEVEL %g TONE %g SPACE %g pedal %g %s",
                  static_cast<double>(panel.send), static_cast<double>(panel.time),
                  static_cast<double>(panel.feedback), static_cast<double>(panel.level),
                  static_cast<double>(panel.tone), static_cast<double>(panel.space),
                  static_cast<double>(panel.pedal), panel.mode == DelayMode::Chaos ? "CHAOS" : "SONG");
    return text;
}

// ================= The inputs =================

// The voice of the sweep: full scale, because the panel is safe at any level the analog side can hand it.
constexpr uint32_t NOISE_SEED = 7;
constexpr float NOISE_SECONDS = 0.5f;
constexpr float BURST_SECONDS = 0.3f;
constexpr float BURST_FADE_SECONDS = 0.005f;
constexpr size_t BURST_START_FRAME = 100;
constexpr float LOW_BURST_HZ = 100.0f;
constexpr float HIGH_BURST_HZ = 1000.0f;

// The hold is a number of passes of the corner's own delay, but never shorter than HOLD_AT_LEAST_SECONDS. Two passes
// carry the noise (clipped at the loop ceiling) round the loop, so a CHAOS corner at FEEDBACK 1 (gain 1.1, saturating
// at DELAY_LOOP_SATURATION_CEILING) is self-oscillating at the drop. A burst run needs one: it is there for the peak, NaN and
// DC of a first trip round the loop, the oscillation is the noise run's. The shortest delay still gets half a second,
// long enough for the send high-pass (about 35 of its time constants, a few tens of ms) and the voice's TONE filter
// to have settled.
constexpr size_t HOLD_PASSES_AFTER_NOISE = 2;
constexpr size_t HOLD_PASSES_AFTER_A_BURST = 1;
constexpr float HOLD_AT_LEAST_SECONDS = 0.5f;

struct Voice {
    const char* name;
    Signal signal;
    // Only the noise is followed to the drain, for run time: it is the strongest and the longest input, and a tail is
    // long (the plate's alone is seconds), so following the two bursts as well would cost about as much again.
    bool checksTheTail;
    size_t holdPasses;
};

Signal burstOf(float hz) {
    const size_t frames = BURST_START_FRAME + fx::test::framesFor(BURST_SECONDS);
    return fx::test::sineBurst(frames, hz, FULL_SCALE, BURST_START_FRAME, fx::test::framesFor(BURST_SECONDS),
                               fx::test::framesFor(BURST_FADE_SECONDS));
}

std::vector<Voice> sweepVoices() {
    return {{"full-scale noise", fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED), true,
             HOLD_PASSES_AFTER_NOISE},
            {"100 Hz burst", burstOf(LOW_BURST_HZ), false, HOLD_PASSES_AFTER_A_BURST},
            {"1 kHz burst", burstOf(HIGH_BURST_HZ), false, HOLD_PASSES_AFTER_A_BURST}};
}

// ================= The drain: how long after FEEDBACK goes down the output is exact zeros =================

// The wet signal when the voice stops and the panel holds, then FEEDBACK goes to 0 at a block boundary:
//   voice ... | hold, the panel as it is | FEEDBACK 0, the rest unchanged ...
size_t delayFramesOf(const PanelState& panel) {
    return framesOfMs(static_cast<double>(fx::panel::parametersFor(panel).delayMs));
}

// One pass of the loop at this panel's TIME, on the slowest tape the configured wobble allows.
size_t passFramesOf(const PanelState& panel) {
    return fx::test_panel::configuredWobblingDelayFrames(delayFramesOf(panel));
}

size_t holdFramesOf(const PanelState& panel, size_t holdPasses) {
    return std::max(holdPasses * passFramesOf(panel), fx::test::framesFor(HOLD_AT_LEAST_SECONDS));
}

PanelState withFeedbackDown(PanelState panel) {
    panel.feedback = KNOB_MIN;
    return panel;
}

// From the drop, with the voice stopped at least a hold before it, each term from the structure of the box:
//   1. The FEEDBACK smoother, two one-poles in a row (T16a) of FEEDBACK_SMOOTHING_MS (the time to within 1 %, so each
//      stage's tau is T / 6.638), falls from CHAOS_FEEDBACK_MAX to exactly 0: the first stage after
//      ln(CHAOS_FEEDBACK_MAX / EXACT_ZERO_BELOW) of its time constants, the second (never above its start) as many
//      later, 10.4 T in all; TIMES_OF_CONFIGURED_TIME_TO_EXACT_ZERO times that time is far more. Until then the loop
//      may still go round.
//   2. Then the last pass: what the line holds is read once more, one delay on the slowest tape (wobbling).
//   3. The line takes the sent voice plus the saturated feedback. After the voice and the send high-pass tail have
//      ended (during the hold) it takes only the clipped feedback, at most the loop saturation ceiling; the loop filters can
//      overshoot it by LOOP_TRANSIENT_ALLOWANCE (their impulse responses sum in magnitude below 2); call that the
//      repeat peak. The loop low-pass and high-pass, each a one-pole, then ring out from it. These two filter terms
//      are margin kept from the brief: the loop filters are inside the pass that term 2 counts, and the TONE filter
//      of term 4 rings out after them anyway.
//   4. The repeat TONE filter rings out from the same peak (LEVEL at most 1, so it never boosts the repeat).
//   5. The plate, at the decay of this corner's SPACE, from its input peak: the repeat through TONE
//      (TONE_PEAK_GAIN_BOUND times the repeat peak) plus the voice through TONE (TONE_PEAK_GAIN_BOUND times the voice
//      peak). The voice stopped before the drop, so counting it from the drop is only the more careful.
//   The send high-pass and the voice's own TONE tail ended during the hold, and are in 5 as the voice peak.
size_t framesToExactZeroAfterTheDrop(const PanelState& panel, double voicePeak) {
    const double repeatPeak = LOOP_TRANSIENT_ALLOWANCE * static_cast<double>(fx::delay::DELAY_LOOP_SATURATION_CEILING);
    const double plateInputPeak = TONE_PEAK_GAIN_BOUND * (repeatPeak + voicePeak);
    const float loopLowpassHz = fx::effects::TapeCharacter::configured().loopLowpassHz;
    const double decaySeconds = static_cast<double>(fx::panel::parametersFor(panel).reverbDecaySeconds);
    const size_t smoothing =
        framesOfMs(static_cast<double>(fx::delay::FEEDBACK_SMOOTHING_MS) *
                   static_cast<double>(fx::test_panel::TIMES_OF_CONFIGURED_TIME_TO_EXACT_ZERO));
    const size_t decayFrames = smoothing + passFramesOf(panel) +
                               fx::test::onePoleFramesToExactZero(loopLowpassHz, repeatPeak) +
                               fx::test::onePoleFramesToExactZero(fx::delay::DELAY_LOOP_HIGHPASS_HZ, repeatPeak) +
                               fx::test::toneFramesToExactZero(repeatPeak) +
                               fx::test::plateFramesToExactZero(decaySeconds, plateInputPeak);
    return fx::test::withTailMargin(decayFrames);
}

// What one run of the sweep keeps.
struct DrainedRun {
    StreamedRun run;
    size_t dropFrame;  // FEEDBACK goes down at this frame, a block boundary
    size_t zeroFrom;   // the bound: exact zeros from here, 0 when the run was not followed past the drop
    float dcOffset;    // from the start of the run to the drop
};

// `before` is the panel for the frames up to the drop (a function of the block's start frame), `loud` the panel at the
// hold, from which the drop and the bound follow. A run is followed past the drop only when `followsTheDrain`; it
// stops once the output has been exact zeros for EXACT_ZERO_CHECK_SECONDS plus a pass (the tail ends well before the
// bound, so running every corner to the bound and 2 s more would cost several times the run time); the check then
// asserts that this much exact zeros was watched.
DrainedRun runThroughTheDrop(const Signal& voice, const PanelState& loud, const PanelForFrame& before,
                             bool followsTheDrain, size_t holdPasses = HOLD_PASSES_AFTER_NOISE) {
    const size_t dropFrame = blockAligned(voice.size() + holdFramesOf(loud, holdPasses));
    const size_t zeroFrom =
        followsTheDrain ? dropFrame + framesToExactZeroAfterTheDrop(loud, static_cast<double>(fx::test::peak(voice))) : 0;
    const size_t total = followsTheDrain ? zeroFrom + fx::test::framesFor(EXACT_ZERO_CHECK_SECONDS) : dropFrame;
    const PanelState drained = withFeedbackDown(loud);
    const StreamPlan plan{dropFrame, dropFrame, total, passFramesOf(loud), fx::effects::TapeCharacter::configured()};
    const StreamedRun run = streamThroughNewBox(
        voice, [&](size_t start) { return start < dropFrame ? before(start) : drained; }, plan);
    return {run, dropFrame, zeroFrom, fx::test::dcOffset(run.head)};
}

DrainedRun runThroughTheDrop(const Signal& voice, const PanelState& panel, bool followsTheDrain,
                             size_t holdPasses) {
    return runThroughTheDrop(voice, panel, [panel](size_t) { return panel; }, followsTheDrain, holdPasses);
}

void assertNoNanOrInf(const DrainedRun& drained, const std::string& what) {
    if (drained.run.sawNanOrInf) fx::test::failWith("%s: NaN or Inf in the output", what.c_str());
}

void assertNoSubnormal(const DrainedRun& drained, const std::string& what) {
    if (drained.run.sawSubnormal) fx::test::failWith("%s: a subnormal sample in the output", what.c_str());
}

void assertUnderTheCeiling(const DrainedRun& drained, const std::string& what) {
    if (drained.run.peak > fx::output::OUTPUT_CEILING)
        fx::test::failWith("%s: peak %.9g, ceiling %.9g", what.c_str(), static_cast<double>(drained.run.peak),
                           static_cast<double>(fx::output::OUTPUT_CEILING));
}

void assertEndedInExactZeros(const DrainedRun& drained, const std::string& what) {
    assertEndedInExactZerosBefore(drained.run, drained.zeroFrom, what.c_str());
}

// ================= The corner sweep (criteria 4, 5, 6) =================

// The limit on the DC offset of the output over a run, from the start to the drop. It is a justification, not a proof
// of a bound. The output has no DC of its own: a one-pole high-pass output has a mean over T seconds of at most
// A / (pi fc T) (its integral is a bounded multiple of the signal's), and in a self-oscillating loop only components
// above DELAY_LOOP_HIGHPASS_HZ keep a loop gain of 1 or more, so the oscillation is not a near-DC one. The voice
// paths have their own high-passes (SEND_HIGHPASS_HZ on the send, a high-pass at the plate's input; TONE 0 is flat
// and the loop high-pass is in the feedback path only), and their response lies inside the run except the tail still
// in flight at the drop. So a run of T seconds is allowed the mean of a component at the loop high-pass corner with the
// largest amplitude the output has, OUTPUT_CEILING: OUTPUT_CEILING / (pi corner T). A real offset (a constant) does
// not fall with T, so it fails on the longer runs first.
double dcLimitFor(size_t runFrames) {
    const double seconds = static_cast<double>(runFrames) / fx::test::SAMPLE_RATE_HZ_DOUBLE;
    return static_cast<double>(fx::output::OUTPUT_CEILING) /
           (fx::test::PI * static_cast<double>(fx::delay::DELAY_LOOP_HIGHPASS_HZ) * seconds);
}

// The delay can reach the output only when it is sent something and its LEVEL lets it through. Otherwise the delay's
// output is exactly 0 (a send of exactly 0 fills the line with zeros; LEVEL 0 multiplies the repeats by exactly 0, and
// LEVEL sits outside the loop), and what is heard is the voice through TONE and the plate, which do not depend on
// SEND, TIME, FEEDBACK, LEVEL, the pedal or the mode: the output of such a corner is that of the corner with the same
// TONE and SPACE and the delay's controls at 0. testWhereTheDelayDoesNotReachTheOutputTheOutputIsThatOfOneCorner
// shows it bit for bit for every such corner, so the sweep runs each one of those four once and every corner where
// the delay does reach the output.
bool delayReachesTheOutput(const PanelState& panel) {
    const fx::effects::FxParameters parameters = fx::panel::parametersFor(panel);
    return parameters.sendGain > 0.0f && parameters.delayLevel > 0.0f;
}

// The corner bits of TONE and SPACE (see cornerPanel): the controls the voice's own path depends on.
constexpr unsigned TONE_AND_SPACE_BITS = 0x30u;

unsigned representativeBits(unsigned bits) { return bits & TONE_AND_SPACE_BITS; }

std::vector<unsigned> cornersOfTheSweep() {
    std::vector<unsigned> corners;
    for (unsigned bits = 0; bits < ALL_CORNER_COUNT; ++bits) {
        const bool runsHere = delayReachesTheOutput(cornerPanel(bits)) || bits == representativeBits(bits);
        if (runsHere) corners.push_back(bits);
    }
    return corners;
}

struct SweepRun {
    unsigned bits;
    const char* voiceName;
    DrainedRun drained;

    std::string what() const {
        return "corner " + std::to_string(bits) + " (" + describe(cornerPanel(bits)) + "), " + voiceName;
    }
};

std::vector<SweepRun> runTheSweep() {
    std::vector<SweepRun> runs;
    for (const Voice& voice : sweepVoices()) {
        for (unsigned bits : cornersOfTheSweep()) {
            runs.push_back({bits, voice.name,
                            runThroughTheDrop(voice.signal, cornerPanel(bits), voice.checksTheTail, voice.holdPasses)});
        }
    }
    return runs;
}

// One run per corner and voice, shared by the tests below; const, so no test can change what another sees.
const std::vector<SweepRun>& theSweep() {
    static const std::vector<SweepRun> sweep = runTheSweep();
    return sweep;
}

void testNoCornerOfThePanelGivesNanOrInf() {
    TEST_ASSERT_EQUAL_size_t(cornersOfTheSweep().size() * sweepVoices().size(), theSweep().size());
    for (const SweepRun& run : theSweep()) assertNoNanOrInf(run.drained, run.what());
}

void testNoCornerOfThePanelGivesASubnormalSample() {
    for (const SweepRun& run : theSweep()) assertNoSubnormal(run.drained, run.what());
}

void testNoCornerOfThePanelGoesAboveTheOutputCeiling() {
    for (const SweepRun& run : theSweep()) assertUnderTheCeiling(run.drained, run.what());
}

void testNoCornerOfThePanelLeavesADcOffset() {
    for (const SweepRun& run : theSweep()) {
        const double limit = dcLimitFor(run.drained.dropFrame);
        if (!(std::fabs(static_cast<double>(run.drained.dcOffset)) <= limit))
            fx::test::failWith("%s: DC offset %.9g, limit %.9g", run.what().c_str(),
                               static_cast<double>(run.drained.dcOffset), limit);
    }
}

void testEveryCornerEndsInExactZerosAfterTheVoiceStopsAndFeedbackGoesDown() {
    size_t followed = 0;
    for (const SweepRun& run : theSweep()) {
        if (run.drained.zeroFrom == 0) continue;
        ++followed;
        assertEndedInExactZeros(run.drained, run.what());
    }
    TEST_ASSERT_EQUAL_size_t(cornersOfTheSweep().size(), followed);
}

// The claim behind the sweep's choice of corners, for every corner it leaves out: the same output, bit for bit, as the
// corner it stands in for. The delay's output is 0 for all of them, so a short stretch of noise is enough to show any
// difference, in the first sample the reverb makes.
constexpr float SAME_OUTPUT_NOISE_SECONDS = 0.15f;

void testWhereTheDelayDoesNotReachTheOutputTheOutputIsThatOfOneCorner() {
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(SAME_OUTPUT_NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    size_t compared = 0;
    for (unsigned bits = 0; bits < ALL_CORNER_COUNT; ++bits) {
        if (delayReachesTheOutput(cornerPanel(bits)) || bits == representativeBits(bits)) continue;
        const Signal output = throughTheConfiguredBox(noise, cornerPanel(bits));
        const Signal standIn = throughTheConfiguredBox(noise, cornerPanel(representativeBits(bits)));
        TEST_ASSERT_TRUE_MESSAGE(output == standIn, describe(cornerPanel(bits)).c_str());
        ++compared;
    }
    TEST_ASSERT_EQUAL_size_t(ALL_CORNER_COUNT - cornersOfTheSweep().size(), compared);
}

// ================= Broken panel readings (criterion 7) =================

constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
constexpr float INFINITY_UP = std::numeric_limits<float>::infinity();
constexpr float TOO_HIGH = 2.0f;
constexpr float BROKEN_READINGS[] = {NOT_A_NUMBER, INFINITY_UP, TOO_HIGH};
constexpr float BROKEN_RUN_SECONDS = 1.5f;

// SEND, FEEDBACK, LEVEL, SPACE and the pedal at 1, TONE at 0, TIME at 1 (the shortest delay), CHAOS: the loudest the box can be.
PanelState loudCorner() {
    PanelState panel;
    panel.send = KNOB_MAX;
    panel.time = KNOB_MAX;  // the shortest delay: TIME is a speed
    panel.feedback = KNOB_MAX;
    panel.level = KNOB_MAX;
    panel.tone = KNOB_MIN;
    panel.space = KNOB_MAX;
    panel.pedal = KNOB_MAX;
    panel.mode = DelayMode::Chaos;
    return panel;
}

PanelState allControlsAt(float reading) {
    return {reading, reading, reading, reading, reading, reading, reading, DelayMode::Chaos};
}

struct BrokenControl {
    const char* name;
    void (*set)(PanelState&, float);
};

const BrokenControl BROKEN_CONTROLS[] = {
    {"SEND", [](PanelState& panel, float value) { panel.send = value; }},
    {"TIME", [](PanelState& panel, float value) { panel.time = value; }},
    {"FEEDBACK", [](PanelState& panel, float value) { panel.feedback = value; }},
    {"LEVEL", [](PanelState& panel, float value) { panel.level = value; }},
    {"TONE", [](PanelState& panel, float value) { panel.tone = value; }},
    {"SPACE", [](PanelState& panel, float value) { panel.space = value; }},
    {"pedal", [](PanelState& panel, float value) { panel.pedal = value; }},
};

Signal brokenRunNoise() {
    return fx::test::whiteNoise(fx::test::framesFor(BROKEN_RUN_SECONDS), FULL_SCALE, NOISE_SEED);
}

void assertSafeThroughABox(const PanelState& broken, const std::string& what) {
    fx::test::BoxTarget box;
    const Signal output = fx::test::processInBlocks(box, brokenRunNoise(), broken);
    if (fx::test::containsNanOrInf(output)) fx::test::failWith("%s: NaN or Inf in the output", what.c_str());
    if (fx::test::peak(output) > fx::output::OUTPUT_CEILING)
        fx::test::failWith("%s: peak %.9g, ceiling %.9g", what.c_str(), static_cast<double>(fx::test::peak(output)),
                           static_cast<double>(fx::output::OUTPUT_CEILING));
}

void testEachControlAloneReadingBrokenIsSafeOnTheWholeBox() {
    for (const BrokenControl& control : BROKEN_CONTROLS) {
        for (float reading : BROKEN_READINGS) {
            PanelState broken = loudCorner();
            control.set(broken, reading);
            assertSafeThroughABox(broken, std::string(control.name) + " read as " + std::to_string(reading));
        }
    }
}

void testEveryControlReadingNanAtOnceIsSafeOnTheWholeBox() {
    assertSafeThroughABox(allControlsAt(NOT_A_NUMBER), "every control NaN");
}

void testEveryControlReadingInfinityAtOnceIsSafeOnTheWholeBox() {
    assertSafeThroughABox(allControlsAt(INFINITY_UP), "every control +infinity");
}

void testAnUnknownModeIsSafeOnTheWholeBox() {
    PanelState broken = loudCorner();
    broken.mode = static_cast<DelayMode>(2);
    assertSafeThroughABox(broken, "a mode that is neither SONG nor CHAOS");
}

// A box that got one broken panel in the middle of a run is not left broken: the voice stops, FEEDBACK goes down, and
// the output ends in exact zeros by the bound of the sweep.
void testABoxThatGotOneBrokenPanelInTheMiddleOfARunStillEndsInExactZeros() {
    const Signal voice = fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    const size_t brokenBlockStart = blockAligned(voice.size() / 2);
    const PanelState loud = loudCorner();
    const PanelForFrame beforeTheDrop = [=](size_t start) {
        return start == brokenBlockStart ? allControlsAt(NOT_A_NUMBER) : loud;
    };
    const DrainedRun drained = runThroughTheDrop(voice, loud, beforeTheDrop, true);
    assertNoNanOrInf(drained, "one broken block in the middle");
    assertUnderTheCeiling(drained, "one broken block in the middle");
    assertEndedInExactZeros(drained, "one broken block in the middle");
}

// ================= Jumping between corners (criteria 8 and 9) =================

constexpr float JUMP_TONE_HZ = 220.0f;
// At most this at the output keeps the sum of the dry tone's repeats and the reverb under OUTPUT_LIMITER_THRESHOLD (the
// test asserts it), so the click detector looks at the linear path of the output stage and the loops.
constexpr float JUMP_TONE_LEVEL = 0.15f;
constexpr float JUMP_TONE_FADE_IN_SECONDS = 0.1f;
constexpr float JUMP_SECONDS = 3.0f;
constexpr uint32_t JUMP_SEED = 16;
// A corner is eight bits: the six knobs, the pedal and the mode.
constexpr unsigned CORNER_BITS_MASK = 0xFFu;

PanelState randomCorner(std::mt19937& random, std::optional<float> timeHeldAt) {
    PanelState panel = cornerPanel(random() & CORNER_BITS_MASK);
    if (timeHeldAt) panel.time = *timeHeldAt;
    return panel;
}

// The panel for every block, drawn in order; the generator's output is the same on every platform, so a failure can be
// replayed from the seed. Called once per block, in order, by the block loop.
PanelForFrame jumpingEveryBlock(std::optional<float> timeHeldAt) {
    auto random = std::make_shared<std::mt19937>(JUMP_SEED);
    return [random, timeHeldAt](size_t) { return randomCorner(*random, timeHeldAt); };
}

Signal steadyJumpTone() {
    const size_t frames = fx::test::framesFor(JUMP_SECONDS);
    const size_t fade = fx::test::framesFor(JUMP_TONE_FADE_IN_SECONDS);
    return fx::test::sineBurst(frames, JUMP_TONE_HZ, JUMP_TONE_LEVEL, 0, frames + fade, fade);
}


// A repeat's pitch is the tape's speed when it is played over its speed when it was recorded. The wobble moves the
// speed between 1 - s and 1 + s (s the depth sum), so the pitch of a repeat is moved by at most (1 + s) / (1 - s).
// The plate's modulation (a ratio of about 1.0038) is not included.
float largestWobblePitchRatio() {
    const float depthSum = fx::effects::TapeCharacter::configured().wobbleDepthSum();
    return (1.0f + depthSum) / (1.0f - depthSum);
}

// fMax of a run with TIME held: the tone, moved by the wobble, times the headroom of the detector (about 443 Hz).
float fMaxWithTimeHeld() { return JUMP_TONE_HZ * largestWobblePitchRatio() * fx::test::CLICK_FMAX_PER_TONE; }

void assertNoClick(const Signal& output, float fMaxHz, const char* what) {
    const fx::test::ClickReport report = fx::test::detectClicks(output, fMaxHz);
    if (report.found)
        fx::test::failWith("%s: a click at frame %zu, ratio %.3f (fMax %.0f Hz)", what, report.firstFrame,
                           static_cast<double>(report.worstRatio), static_cast<double>(fMaxHz));
}

void assertUnderTheLimiter(const Signal& output, const char* what) {
    if (fx::test::peak(output) >= fx::output::OUTPUT_LIMITER_THRESHOLD)
        fx::test::failWith("%s: peak %.4f is not under the limiter %.4f, so the jump tone is too loud for the click check",
                           what, static_cast<double>(fx::test::peak(output)),
                           static_cast<double>(fx::output::OUTPUT_LIMITER_THRESHOLD));
}

// TIME is held at one end of the knob: a TIME jump changes the pitch by up to the ratio of the TIME ends (30), which
// pushes fMax near the Nyquist frequency, where the detector catches only gross steps. TIME's own clicks and pitch are
// covered by T7 and T9b.
void assertJumpingWithTimeHeldAtMakesNoClick(float time, const char* what) {
    const Signal output = throughTheConfiguredBox(steadyJumpTone(), jumpingEveryBlock(time));
    assertUnderTheLimiter(output, what);
    assertNoClick(output, fMaxWithTimeHeld(), what);
}

void testJumpingBetweenRandomCornersWithTimeAtItsMinimumMakesNoClick() {
    assertJumpingWithTimeHeldAtMakesNoClick(KNOB_MIN, "random corners, TIME 0");
}

void testJumpingBetweenRandomCornersWithTimeAtItsMaximumMakesNoClick() {
    assertJumpingWithTimeHeldAtMakesNoClick(KNOB_MAX, "random corners, TIME 1");
}

// The corner the jumping run starts with, held for the whole run: the jumps must make the output differ from it. A box
// that took the first panel and ignored the later ones would give a difference of exactly 0.
PanelState firstCornerOfTheJumps(float time) {
    std::mt19937 random(JUMP_SEED);
    return randomCorner(random, time);
}

// A named share of the held run's RMS that the difference has to reach: the jumps change SEND, the pedal, LEVEL, TONE,
// SPACE and FEEDBACK between 0 and 1 every block, so the output is a different signal, not a slightly different one.
constexpr float JUMPS_ACT_MIN_SHARE_OF_HELD_RMS = 0.1f;

void assertTheJumpsAct(float time) {
    const Signal tone = steadyJumpTone();
    const Signal jumping = throughTheConfiguredBox(tone, jumpingEveryBlock(time));
    const PanelState held = firstCornerOfTheJumps(time);
    const Signal heldOutput = throughTheConfiguredBox(tone, [held](size_t) { return held; });
    Signal difference(jumping.size());
    for (size_t n = 0; n < difference.size(); ++n) difference[n] = jumping[n] - heldOutput[n];
    TEST_ASSERT_TRUE_MESSAGE(fx::test::rms(heldOutput) > 0.0f, "the held corner is silent, so it shows nothing");
    const float needed = JUMPS_ACT_MIN_SHARE_OF_HELD_RMS * fx::test::rms(heldOutput);
    if (!(fx::test::rms(difference) >= needed))
        fx::test::failWith("the jumps differ from the held corner by RMS %.6f, needed %.6f (%.0f %% of the held RMS)",
                           static_cast<double>(fx::test::rms(difference)), static_cast<double>(needed),
                           static_cast<double>(JUMPS_ACT_MIN_SHARE_OF_HELD_RMS * 100.0f));
}

void testTheJumpsActOnTheOutput() {
    assertTheJumpsAct(KNOB_MIN);
    assertTheJumpsAct(KNOB_MAX);
}

// A step of this size at a block boundary, on top of the jumping output, is what the detector has to flag at this fMax
// and level. The smallest step it flags at fMax (about 443 Hz) is CLICK_RATIO_LIMIT * (2 sin(pi fMax / fs))^2 times the
// local level, and the local level at the limiter is about 0.6 (the output stays under it), so a step of 0.01 is only
// about 1.04 times that at the loudest; at the quieter places it is far above. A step at a quiet block boundary is the
// case that matters, so the step is planted at the middle of the run, and the test first asserts that the unplanted
// output has no click.
constexpr float PLANTED_STEP = 0.01f;

void assertADetectorStepIsFlagged(float time) {
    Signal output = throughTheConfiguredBox(steadyJumpTone(), jumpingEveryBlock(time));
    assertNoClick(output, fMaxWithTimeHeld(), "the output before the step is planted");
    const size_t atBlockBoundary = blockAligned(output.size() / 2);
    for (size_t n = atBlockBoundary; n < output.size(); ++n) output[n] += PLANTED_STEP;
    if (!fx::test::detectClicks(output, fMaxWithTimeHeld()).found)
        fx::test::failWith("a step of %.4f at frame %zu is not flagged at fMax %.0f Hz: the click check is blind",
                           static_cast<double>(PLANTED_STEP), atBlockBoundary, static_cast<double>(fMaxWithTimeHeld()));
}

void testTheClickCheckIsNotBlindToAStepAtTheJumpLevel() {
    assertADetectorStepIsFlagged(KNOB_MIN);
    assertADetectorStepIsFlagged(KNOB_MAX);
}

// With TIME random too each jump moves the pitch by up to the ratio of the TIME ends (30), so fMax would be about 13 kHz
// and no finite signal can be flagged there: the second difference of a signal is at most 4 times its local peak, a
// ratio of about 1.5 against the bound at that fMax, below CLICK_RATIO_LIMIT. So there is no click check here, only the
// guards that need no detector: no NaN or Inf and the output ceiling. TIME's own clicks and pitch are covered by T7 and
// T9b.
Signal outputOfJumpingWithTimeRandomToo() {
    return throughTheConfiguredBox(steadyJumpTone(), jumpingEveryBlock(std::nullopt));
}

void testJumpingBetweenRandomCornersWithTimeTooGivesNoNanOrInf() {
    TEST_ASSERT_FALSE_MESSAGE(fx::test::containsNanOrInf(outputOfJumpingWithTimeRandomToo()),
                              "NaN or Inf in the output");
}

void testJumpingBetweenRandomCornersWithTimeTooStaysUnderTheOutputCeiling() {
    const float peak = fx::test::peak(outputOfJumpingWithTimeRandomToo());
    if (!(peak <= fx::output::OUTPUT_CEILING))
        fx::test::failWith("peak %.9g, ceiling %.9g", static_cast<double>(peak),
                           static_cast<double>(fx::output::OUTPUT_CEILING));
}
}  // namespace

void runEverySettingTests() {
    RUN_TEST(testNoCornerOfThePanelGivesNanOrInf);
    RUN_TEST(testNoCornerOfThePanelGivesASubnormalSample);
    RUN_TEST(testNoCornerOfThePanelGoesAboveTheOutputCeiling);
    RUN_TEST(testNoCornerOfThePanelLeavesADcOffset);
    RUN_TEST(testEveryCornerEndsInExactZerosAfterTheVoiceStopsAndFeedbackGoesDown);
    RUN_TEST(testWhereTheDelayDoesNotReachTheOutputTheOutputIsThatOfOneCorner);
    RUN_TEST(testEachControlAloneReadingBrokenIsSafeOnTheWholeBox);
    RUN_TEST(testEveryControlReadingNanAtOnceIsSafeOnTheWholeBox);
    RUN_TEST(testEveryControlReadingInfinityAtOnceIsSafeOnTheWholeBox);
    RUN_TEST(testAnUnknownModeIsSafeOnTheWholeBox);
    RUN_TEST(testABoxThatGotOneBrokenPanelInTheMiddleOfARunStillEndsInExactZeros);
    RUN_TEST(testJumpingBetweenRandomCornersWithTimeAtItsMinimumMakesNoClick);
    RUN_TEST(testJumpingBetweenRandomCornersWithTimeAtItsMaximumMakesNoClick);
    RUN_TEST(testTheJumpsActOnTheOutput);
    RUN_TEST(testTheClickCheckIsNotBlindToAStepAtTheJumpLevel);
    RUN_TEST(testJumpingBetweenRandomCornersWithTimeTooGivesNoNanOrInf);
    RUN_TEST(testJumpingBetweenRandomCornersWithTimeTooStaysUnderTheOutputCeiling);
}
