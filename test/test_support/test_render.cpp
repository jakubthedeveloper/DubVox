#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "effects/tape_character.h"
#include "failure_messages.h"
#include "fx_config.h"
#include "generators.h"
#include "panel/panel_voicing.h"
#include "render.h"
#include "scenario.h"
#include "targets.h"

using fx::audio::BLOCK_FRAMES;
using fx::audio::SAMPLE_RATE_HZ;
using fx::test::Scenario;
using fx::test::Signal;
using fx::test::failWithLimit;

namespace {
// The block's start time is block * 64 / 44100, computed in float and in double.
constexpr float BLOCK_TIME_TOLERANCE = 1e-6f;

class RecordingTarget : public fx::test::RenderTarget {
 public:
    void setPanel(const fx::panel::PanelState& panel) override {
        panels.push_back(panel);
        current = panel;
        panelSet = true;
    }
    void process(const float* input, float* output, size_t frames) override {
        blockFrames.push_back(frames);
        panelSetBeforeEachBlock = panelSetBeforeEachBlock && panelSet;
        panelsInEffect.push_back(current);
        for (size_t i = 0; i < frames; ++i) output[i] = input[i];
    }
    std::vector<fx::panel::PanelState> panels;
    std::vector<fx::panel::PanelState> panelsInEffect;  // the last setPanel, at each process call
    fx::panel::PanelState current;
    bool panelSet = false;
    bool panelSetBeforeEachBlock = true;
    std::vector<size_t> blockFrames;
};

Scenario parsed(const std::string& text) {
    const auto result = fx::test::parseScenario(text, "");
    TEST_ASSERT_TRUE(std::holds_alternative<Scenario>(result));
    return std::get<Scenario>(result);
}

void testBypassReturnsTheInputSampleForSample() {
    const Scenario scenario = parsed("length 1\ninput noise\n");
    const Signal input = *fx::test::buildInput(scenario);
    fx::test::BypassTarget target;

    const fx::test::RenderResult result = fx::test::render(input, scenario, target);

    TEST_ASSERT_TRUE(input == result.input);
    TEST_ASSERT_TRUE(input == result.output);
}

void testTheTargetGetsWholeBlocksAndOnePanelPerBlock() {
    const Scenario scenario = parsed("length 1\ninput sine 440\n");
    const Signal input = *fx::test::buildInput(scenario);
    RecordingTarget target;

    fx::test::render(input, scenario, target);

    const size_t fullBlocks = input.size() / BLOCK_FRAMES;
    const size_t blocks = fullBlocks + (input.size() % BLOCK_FRAMES != 0 ? 1 : 0);
    TEST_ASSERT_EQUAL_size_t(blocks, target.blockFrames.size());
    TEST_ASSERT_EQUAL_size_t(blocks, target.panels.size());
    for (size_t b = 0; b < fullBlocks; ++b) TEST_ASSERT_EQUAL_size_t(BLOCK_FRAMES, target.blockFrames[b]);
    TEST_ASSERT_EQUAL_size_t(input.size() % BLOCK_FRAMES != 0 ? input.size() % BLOCK_FRAMES : BLOCK_FRAMES,
                             target.blockFrames.back());
}

void testThePanelIsSetBeforeEveryBlockIsProcessed() {
    const Scenario scenario = parsed("length 1\ninput sine 440\n");
    RecordingTarget target;

    fx::test::render(*fx::test::buildInput(scenario), scenario, target);

    TEST_ASSERT_FALSE(target.blockFrames.empty());
    TEST_ASSERT_TRUE(target.panelSetBeforeEachBlock);
}

void testTheKnobsAreReadAtTheStartOfEachBlock() {
    const Scenario scenario = parsed("length 1\ninput sine 440\nmove SEND to 1 at 0 over 1\n");
    RecordingTarget target;

    fx::test::render(*fx::test::buildInput(scenario), scenario, target);

    TEST_ASSERT_FALSE(target.panelsInEffect.empty());
    for (size_t b = 0; b < target.panelsInEffect.size(); ++b) {
        const float blockStartSeconds = static_cast<float>(b * BLOCK_FRAMES) / static_cast<float>(SAMPLE_RATE_HZ);
        TEST_ASSERT_FLOAT_WITHIN(BLOCK_TIME_TOLERANCE, blockStartSeconds, target.panelsInEffect[b].send);
    }
}

void testBypassIsATargetAndAnUnknownNameIsNot() {
    TEST_ASSERT_NOT_NULL(fx::test::makeTarget("bypass").get());
    TEST_ASSERT_NULL(fx::test::makeTarget("no-such-target").get());
}

void testEveryKnownTargetNameMakesATarget() {
    for (const char* name : {"bypass", "box", "no-such-target"}) {
        TEST_ASSERT_EQUAL_MESSAGE(fx::test::isKnownTarget(name), fx::test::makeTarget(name) != nullptr, name);
    }
    TEST_ASSERT_TRUE(fx::test::isKnownTarget("bypass"));
    TEST_ASSERT_TRUE(fx::test::isKnownTarget("box"));
    TEST_ASSERT_FALSE(fx::test::isKnownTarget("no-such-target"));
}

// T9c criterion 17: `render --target <name>` with an unknown name prints this text and exits non-zero (main prints it
// unchanged): a one-line error that names the target, then the usage.
void testAnUnknownTargetNameGivesAOneLineErrorAndThenTheUsage() {
    const std::string error = fx::test::unknownTargetError("no-such-target");
    TEST_ASSERT_EQUAL_STRING((std::string("unknown target \"no-such-target\"\n") + fx::test::RENDER_USAGE).c_str(),
                             error.c_str());
}

void testAKnownTargetNameGivesNoError() {
    for (const char* name : {fx::test::BYPASS_TARGET_NAME, fx::test::BOX_TARGET_NAME, fx::test::BOX_PLAIN_TARGET_NAME,
                             fx::test::BOX_DARK_3500_TARGET_NAME}) {
        TEST_ASSERT_EQUAL_STRING_MESSAGE("", fx::test::unknownTargetError(name).c_str(), name);
    }
}

void testBoxIsATarget() {
    TEST_ASSERT_TRUE(fx::test::isKnownTarget(fx::test::BOX_TARGET_NAME));
    TEST_ASSERT_NOT_NULL(fx::test::makeTarget("box").get());
}

void testAScenarioWithTheBoxTargetRendersAsLongAsTheInputWithoutNanOrInf() {
    const Scenario scenario = parsed("length 1\ntarget box\ninput noise\nset SEND 0.7\n");
    TEST_ASSERT_EQUAL_STRING("box", fx::test::targetName(scenario).c_str());
    const Signal input = *fx::test::buildInput(scenario);
    const auto target = fx::test::makeTarget(fx::test::targetName(scenario));

    const fx::test::RenderResult result = fx::test::render(input, scenario, *target);

    TEST_ASSERT_EQUAL_size_t(input.size(), result.output.size());
    TEST_ASSERT_FALSE(fx::test::containsNanOrInf(result.output));
}

// T9c criterion 17: every listening target exists and renders a short scenario with repeats, CHAOS included.
void testEveryListeningTargetRendersWithoutNanOrInf() {
    const Scenario scenario = parsed(
        "length 1.5\ninput vowel 220 at 0 for 0.5\nset SEND 1\nset TIME 0\nset LEVEL 1\nset FEEDBACK 1\n"
        "set MODE CHAOS\nset MODE SONG at 1\n");
    const Signal input = *fx::test::buildInput(scenario);
    for (const char* name :
         {fx::test::BOX_TARGET_NAME, fx::test::BOX_PLAIN_TARGET_NAME, fx::test::BOX_WOW_STRONG_TARGET_NAME,
          fx::test::BOX_HISS_HEAD_TARGET_NAME, fx::test::BOX_HISS_LOOP_TARGET_NAME, fx::test::BOX_SAT_CUBIC_TARGET_NAME,
          fx::test::BOX_SAT_TANH_TARGET_NAME, fx::test::BOX_DARK_4500_TARGET_NAME,
          fx::test::BOX_DARK_3500_TARGET_NAME}) {
        TEST_ASSERT_TRUE_MESSAGE(fx::test::isKnownTarget(name), name);
        const auto target = fx::test::makeTarget(name);
        TEST_ASSERT_NOT_NULL_MESSAGE(target.get(), name);
        const fx::test::RenderResult result = fx::test::render(input, scenario, *target);
        TEST_ASSERT_EQUAL_size_t(input.size(), result.output.size());
        TEST_ASSERT_FALSE_MESSAGE(fx::test::containsNanOrInf(result.output), name);
        TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(result.output) > 0.0f, name);
    }
}

// ---- T9c: each listening target differs from `box` in the aspect it names. Every target is `box` with one setting
// changed, with the same wobble and hiss seeds, so what differs is that setting.

// A steady tone into the delay at FEEDBACK 0: from the first repeat on, the output is the tone through the moving tape.
const char* const STEADY_TONE_SCENARIO = "length 3\ninput sine 1000 level 0.3\nset SEND 1\nset TIME 0.3\nset LEVEL 1\n";
constexpr float PITCH_FROM_SECONDS = 0.5f;
constexpr float PITCH_WINDOW_SECONDS = 0.05f;
// A delayed sine without wobble: the zero-crossing estimate of its pitch is steady to far below this.
constexpr double STEADY_PITCH_SPREAD_HZ = 0.01;
// The strong wobble is the box's scaled by the ratio of the depth sums (same seed, same shape): its pitch spreads by
// that ratio, within what the 50 ms windows and the hiss blur (measured within 0.5 %).
constexpr double WOBBLE_RATIO_TOLERANCE = 0.05;

// A quiet burst, shorter than the delay, into a loop at FEEDBACK 0.8: about 0.32 in the loop, below the knee, so the
// box's loop is linear there; its passes come back apart.
const char* const LOOP_BURST_SCENARIO_FORMAT =
    "length 1.5\ninput burst %g at %g for %g level 0.4\nset SEND 1\nset TIME 0.5\nset LEVEL 1\nset FEEDBACK 0.8\n";
constexpr float LOOP_BURST_AT_SECONDS = 0.1f;
constexpr float LOOP_BURST_SECONDS = 0.1f;
constexpr float LOOP_BURST_HZ = 1000.0f;
// The settled middle of a pass: past the burst's fades and the wobble's shift of its arrival (well under 5 ms).
constexpr float PASS_EDGE_SECONDS = 0.02f;
// Where to look for a partial the wobble may have moved (by up to 2 times the largest depth sum, 2 %), in steps
// well inside the window's main lobe (about 30 Hz wide over the 60 ms pass).
constexpr double PARTIAL_SEARCH_SHARE = 0.02;
constexpr double PARTIAL_SEARCH_STEP_HZ = 2.0;
constexpr double THIRD_HARMONIC = 3.0;
// The third harmonic over the fundamental of the second pass: the cubic gives k A^2 / 4 = 4.7e-3 at A = 0.32 (the
// rational tanh about twice that; measured 4.5e-3 and 8.6e-3); the box's knee gives only the hiss's share of the
// window (measured 8e-5).
constexpr double CURVE_THIRD_HARMONIC_SHARE = 1e-3;
// Above every candidate corner: the 4500 Hz low-pass passes 0.79 of what the configured one does at 8 kHz, the 3500 Hz
// one 0.80 of what the 4500 Hz one does.
constexpr float ABOVE_THE_CORNERS_HZ = 8000.0f;
constexpr double DARKER_AT_MOST = 0.9;
// The hiss targets against the box: at the read head the difference is the raise of the hiss level times the gate,
// on the same noise; the float sums of repeat and hiss round it by an ulp of the output (under 1e-7).
constexpr double SUM_ROUNDING = 1e-6;
constexpr float MS_PER_SECOND = 1000.0f;

Signal renderedThrough(const char* targetName, const Scenario& scenario) {
    const auto target = fx::test::makeTarget(targetName);
    TEST_ASSERT_NOT_NULL_MESSAGE(target.get(), targetName);
    return fx::test::render(*fx::test::buildInput(scenario), scenario, *target).output;
}

// The spread of the pitch of the repeats over 50 ms windows, max minus min.
double pitchSpreadHz(const char* targetName) {
    const Scenario scenario = parsed(STEADY_TONE_SCENARIO);
    const Signal output = renderedThrough(targetName, scenario);
    const size_t window = fx::test::framesFor(PITCH_WINDOW_SECONDS);
    double lowest = 0.0;
    double highest = 0.0;
    for (size_t start = fx::test::framesFor(PITCH_FROM_SECONDS); start + window <= output.size(); start += window) {
        const std::optional<float> pitch = fx::test::pitchHz(fx::test::slice(output, start, window));
        TEST_ASSERT_TRUE_MESSAGE(pitch.has_value(), targetName);
        const double hz = static_cast<double>(*pitch);
        lowest = lowest == 0.0 ? hz : std::min(lowest, hz);
        highest = std::max(highest, hz);
    }
    return highest - lowest;
}

Scenario loopBurstAt(float hz) {
    char text[200];
    std::snprintf(text, sizeof text, LOOP_BURST_SCENARIO_FORMAT, static_cast<double>(hz),
                  static_cast<double>(LOOP_BURST_AT_SECONDS), static_cast<double>(LOOP_BURST_SECONDS));
    return parsed(text);
}

// The settled middle of the second pass of the burst (the first repeat that has been round the loop).
Signal secondPassOf(const char* targetName, float hz) {
    const Scenario scenario = loopBurstAt(hz);
    const float delaySeconds = fx::panel::parametersFor(fx::test::panelAt(scenario, 0.0f)).delayMs / MS_PER_SECOND;
    TEST_ASSERT_TRUE_MESSAGE(delaySeconds > LOOP_BURST_SECONDS, "the passes would overlap");
    const Signal output = renderedThrough(targetName, scenario);
    const size_t start = fx::test::framesFor(LOOP_BURST_AT_SECONDS + 2.0f * delaySeconds + PASS_EDGE_SECONDS);
    return fx::test::slice(output, start, fx::test::framesFor(LOOP_BURST_SECONDS - 2.0f * PASS_EDGE_SECONDS));
}

// The largest amplitude near `hz`, where the wobble may have moved a partial.
double strongestNear(const Signal& signal, double hz) {
    double strongest = 0.0;
    for (double at = hz * (1.0 - PARTIAL_SEARCH_SHARE); at <= hz * (1.0 + PARTIAL_SEARCH_SHARE);
         at += PARTIAL_SEARCH_STEP_HZ)
        strongest = std::max(strongest, static_cast<double>(fx::test::amplitudeAt(signal, static_cast<float>(at))));
    return strongest;
}

double thirdHarmonicShare(const char* targetName) {
    const Signal pass = secondPassOf(targetName, LOOP_BURST_HZ);
    const double fundamental = static_cast<double>(LOOP_BURST_HZ);
    return strongestNear(pass, THIRD_HARMONIC * fundamental) / strongestNear(pass, fundamental);
}

double secondPassAboveTheCorners(const char* targetName) {
    return strongestNear(secondPassOf(targetName, ABOVE_THE_CORNERS_HZ), static_cast<double>(ABOVE_THE_CORNERS_HZ));
}

// The output of a target minus that of the box, sample by sample.
Signal differenceFromTheBox(const char* targetName) {
    const Scenario scenario = loopBurstAt(LOOP_BURST_HZ);
    const Signal target = renderedThrough(targetName, scenario);
    const Signal box = renderedThrough(fx::test::BOX_TARGET_NAME, scenario);
    Signal difference;
    for (size_t n = 0; n < target.size(); ++n) difference.push_back(target[n] - box[n]);
    return difference;
}

void testBoxPlainHoldsThePitchOfItsRepeats() {
    const double plain = pitchSpreadHz(fx::test::BOX_PLAIN_TARGET_NAME);
    if (!(plain < STEADY_PITCH_SPREAD_HZ))
        failWithLimit("box-plain's pitch spreads over Hz", plain, STEADY_PITCH_SPREAD_HZ);
}

void testBoxWaversThePitchOfItsRepeats() {
    const double box = pitchSpreadHz(fx::test::BOX_TARGET_NAME);
    if (!(box > STEADY_PITCH_SPREAD_HZ)) failWithLimit("box's pitch spreads over Hz", box, STEADY_PITCH_SPREAD_HZ);
}

void testBoxWowStrongSpreadsThePitchByTheRatioOfTheDepthSums() {
    const double depthSum = static_cast<double>(fx::effects::TapeCharacter::configured().wobbleDepthSum());
    const double expected = static_cast<double>(fx::delay::TAPE_WOBBLE_MAX_DEPTH) / depthSum;
    const double ratio =
        pitchSpreadHz(fx::test::BOX_WOW_STRONG_TARGET_NAME) / pitchSpreadHz(fx::test::BOX_TARGET_NAME);
    if (std::fabs(ratio - expected) > WOBBLE_RATIO_TOLERANCE * expected)
        failWithLimit("box-wow-strong's pitch spread over box's", ratio, expected);
}

// The most a louder hiss at the read head can add to a sample: the raise of the level (the gate's gain is at most 1).
double hissRaiseAtTheReadHead() {
    return static_cast<double>(fx::delay::HISS_LEVEL_MAX - fx::delay::HISS_LEVEL) + SUM_ROUNDING;
}

void testBoxHissHeadAddsOnlyALouderHissAtTheReadHead() {
    const Signal difference = differenceFromTheBox(fx::test::BOX_HISS_HEAD_TARGET_NAME);
    const double raise = hissRaiseAtTheReadHead();
    TEST_ASSERT_TRUE_MESSAGE(fx::test::rms(difference) > 0.0f, "box-hiss-head is the box");
    const double peak = static_cast<double>(fx::test::peak(difference));
    if (!(peak <= raise)) failWithLimit("box-hiss-head minus box, peak", peak, raise);
}

// At the read head no sample of the difference can exceed the raise of the hiss level (the test above); in the loop
// the hiss of earlier passes comes back on top of this pass's own, so the difference goes beyond that.
void testBoxHissLoopCarriesTheHissRoundTheLoop() {
    const double peak = static_cast<double>(fx::test::peak(differenceFromTheBox(fx::test::BOX_HISS_LOOP_TARGET_NAME)));
    if (!(peak > hissRaiseAtTheReadHead()))
        failWithLimit("box-hiss-loop minus box, peak", peak, hissRaiseAtTheReadHead());
}

void assertAThirdHarmonicWhereTheBoxHasNone(const char* targetName) {
    const double box = thirdHarmonicShare(fx::test::BOX_TARGET_NAME);
    const double curve = thirdHarmonicShare(targetName);
    if (!(box < CURVE_THIRD_HARMONIC_SHARE))
        failWithLimit("box's third harmonic share", box, CURVE_THIRD_HARMONIC_SHARE);
    if (!(curve > CURVE_THIRD_HARMONIC_SHARE)) failWithLimit(targetName, curve, CURVE_THIRD_HARMONIC_SHARE);
}

void testBoxSatCubicBendsAQuietRepeatWithAThirdHarmonic() {
    assertAThirdHarmonicWhereTheBoxHasNone(fx::test::BOX_SAT_CUBIC_TARGET_NAME);
}

void testBoxSatTanhBendsAQuietRepeatWithAThirdHarmonic() {
    assertAThirdHarmonicWhereTheBoxHasNone(fx::test::BOX_SAT_TANH_TARGET_NAME);
}

void testBoxDark4500PassesLessAboveTheCornersThanBox() {
    const double dark = secondPassAboveTheCorners(fx::test::BOX_DARK_4500_TARGET_NAME);
    const double box = secondPassAboveTheCorners(fx::test::BOX_TARGET_NAME);
    if (!(dark < DARKER_AT_MOST * box))
        failWithLimit("box-dark-4500's second pass over box's", dark / box, DARKER_AT_MOST);
}

void testBoxDark3500PassesLessAboveTheCornersThanBoxDark4500() {
    const double darker = secondPassAboveTheCorners(fx::test::BOX_DARK_3500_TARGET_NAME);
    const double dark = secondPassAboveTheCorners(fx::test::BOX_DARK_4500_TARGET_NAME);
    if (!(darker < DARKER_AT_MOST * dark))
        failWithLimit("box-dark-3500's second pass over box-dark-4500's", darker / dark, DARKER_AT_MOST);
}

void testProcessInBlocksGivesTheFixedPanelBeforeEveryBlockAndWholeBlocks() {
    const size_t shortLast = 10;
    const Signal input = fx::test::silence(3 * BLOCK_FRAMES + shortLast);
    fx::panel::PanelState panel;
    panel.send = 0.25f;
    RecordingTarget target;

    const Signal output = fx::test::processInBlocks(target, input, panel);

    TEST_ASSERT_EQUAL_size_t(input.size(), output.size());
    TEST_ASSERT_EQUAL_size_t(4, target.blockFrames.size());
    for (size_t b = 0; b < 3; ++b) TEST_ASSERT_EQUAL_size_t(BLOCK_FRAMES, target.blockFrames[b]);
    TEST_ASSERT_EQUAL_size_t(shortLast, target.blockFrames[3]);
    TEST_ASSERT_TRUE(target.panelSetBeforeEachBlock);
    TEST_ASSERT_EQUAL_size_t(4, target.panels.size());
    for (const auto& given : target.panels) TEST_ASSERT_EQUAL_FLOAT(0.25f, given.send);
    for (const auto& inEffect : target.panelsInEffect) TEST_ASSERT_EQUAL_FLOAT(0.25f, inEffect.send);
}

class SkippingTarget : public fx::test::RenderTarget {
 public:
    void setPanel(const fx::panel::PanelState&) override {}
    void process(const float*, float*, size_t) override {}
};

void testASampleTheTargetDoesNotWriteShowsUpAsNan() {
    SkippingTarget target;

    const Signal output = fx::test::processInBlocks(target, fx::test::silence(BLOCK_FRAMES), fx::panel::PanelState{});

    TEST_ASSERT_TRUE(fx::test::containsNanOrInf(output));
}

void testProcessInBlocksAsksForThePanelAtEachBlockStartFrame() {
    const Signal input = fx::test::silence(2 * BLOCK_FRAMES + 1);
    RecordingTarget target;

    fx::test::processInBlocks(target, input, [](size_t startFrame) {
        fx::panel::PanelState panel;
        panel.time = static_cast<float>(startFrame);
        return panel;
    });

    TEST_ASSERT_EQUAL_size_t(3, target.panelsInEffect.size());
    for (size_t b = 0; b < 3; ++b) {
        TEST_ASSERT_EQUAL_FLOAT(static_cast<float>(b * BLOCK_FRAMES), target.panelsInEffect[b].time);
    }
}
}  // namespace

void runRenderTests() {
    RUN_TEST(testBypassReturnsTheInputSampleForSample);
    RUN_TEST(testTheTargetGetsWholeBlocksAndOnePanelPerBlock);
    RUN_TEST(testThePanelIsSetBeforeEveryBlockIsProcessed);
    RUN_TEST(testTheKnobsAreReadAtTheStartOfEachBlock);
    RUN_TEST(testBypassIsATargetAndAnUnknownNameIsNot);
    RUN_TEST(testEveryKnownTargetNameMakesATarget);
    RUN_TEST(testAnUnknownTargetNameGivesAOneLineErrorAndThenTheUsage);
    RUN_TEST(testAKnownTargetNameGivesNoError);
    RUN_TEST(testBoxIsATarget);
    RUN_TEST(testAScenarioWithTheBoxTargetRendersAsLongAsTheInputWithoutNanOrInf);
    RUN_TEST(testEveryListeningTargetRendersWithoutNanOrInf);
    RUN_TEST(testBoxPlainHoldsThePitchOfItsRepeats);
    RUN_TEST(testBoxWaversThePitchOfItsRepeats);
    RUN_TEST(testBoxWowStrongSpreadsThePitchByTheRatioOfTheDepthSums);
    RUN_TEST(testBoxHissHeadAddsOnlyALouderHissAtTheReadHead);
    RUN_TEST(testBoxHissLoopCarriesTheHissRoundTheLoop);
    RUN_TEST(testBoxSatCubicBendsAQuietRepeatWithAThirdHarmonic);
    RUN_TEST(testBoxSatTanhBendsAQuietRepeatWithAThirdHarmonic);
    RUN_TEST(testBoxDark4500PassesLessAboveTheCornersThanBox);
    RUN_TEST(testBoxDark3500PassesLessAboveTheCornersThanBoxDark4500);
    RUN_TEST(testProcessInBlocksGivesTheFixedPanelBeforeEveryBlockAndWholeBlocks);
    RUN_TEST(testASampleTheTargetDoesNotWriteShowsUpAsNan);
    RUN_TEST(testProcessInBlocksAsksForThePanelAtEachBlockStartFrame);
}
