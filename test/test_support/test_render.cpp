#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "failure_messages.h"
#include "fx_config.h"
#include "generators.h"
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

// ---- T9c criterion 17: what `render` plays a scenario through (main only calls renderTargetName, prints its error).

std::string chosenName(const std::variant<std::string, fx::test::TargetError>& chosen) {
    TEST_ASSERT_TRUE_MESSAGE(std::holds_alternative<std::string>(chosen), "an error instead of a target");
    return std::get<std::string>(chosen);
}

std::string errorOf(const std::variant<std::string, fx::test::TargetError>& chosen) {
    TEST_ASSERT_TRUE_MESSAGE(std::holds_alternative<fx::test::TargetError>(chosen), "a target instead of an error");
    return std::get<fx::test::TargetError>(chosen).message;
}

void testWithoutTargetArgumentTheScenarioTargetPlays() {
    TEST_ASSERT_EQUAL_STRING(fx::test::BOX_TARGET_NAME,
                             chosenName(fx::test::renderTargetName(std::nullopt, fx::test::BOX_TARGET_NAME)).c_str());
}

void testTheTargetArgumentReplacesTheScenarioTarget() {
    for (const char* name : {fx::test::BYPASS_TARGET_NAME, fx::test::BOX_TARGET_NAME, fx::test::BOX_PLAIN_TARGET_NAME,
                             fx::test::BOX_LINEAR_TARGET_NAME, fx::test::BOX_HERMITE_TARGET_NAME}) {
        const auto chosen = fx::test::renderTargetName(std::string(name), fx::test::BYPASS_TARGET_NAME);
        TEST_ASSERT_EQUAL_STRING_MESSAGE(name, chosenName(chosen).c_str(), name);
    }
}

// An unknown name prints a one-line error that names the target, then the usage, and `render` exits non-zero.
void testAnUnknownTargetArgumentGivesAOneLineErrorAndThenTheUsage() {
    const std::string error =
        errorOf(fx::test::renderTargetName(std::string("no-such-target"), fx::test::BOX_TARGET_NAME));
    TEST_ASSERT_EQUAL_STRING((std::string("unknown target \"no-such-target\"\n") + fx::test::RENDER_USAGE).c_str(),
                             error.c_str());
}

// The scenario parser already refuses an unknown target line; should one reach render anyway, it is an error too.
void testAnUnknownScenarioTargetGivesAOneLineError() {
    const std::string error = errorOf(fx::test::renderTargetName(std::nullopt, "no-such-target"));
    TEST_ASSERT_EQUAL_STRING("unknown target \"no-such-target\" in the scenario's target line", error.c_str());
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

// T9c criterion 17 and T10 criterion 22: every listening target exists and renders a short scenario with repeats,
// CHAOS included.
void testEveryListeningTargetRendersWithoutNanOrInf() {
    const Scenario scenario = parsed(
        "length 1.5\ninput vowel 220 at 0 for 0.5\nset SEND 1\nset TIME 0\nset LEVEL 1\nset FEEDBACK 1\n"
        "set MODE CHAOS\nset MODE SONG at 1\n");
    const Signal input = *fx::test::buildInput(scenario);
    for (const char* name : {fx::test::BOX_TARGET_NAME, fx::test::BOX_PLAIN_TARGET_NAME,
                             fx::test::BOX_LINEAR_TARGET_NAME, fx::test::BOX_HERMITE_TARGET_NAME}) {
        TEST_ASSERT_TRUE_MESSAGE(fx::test::isKnownTarget(name), name);
        const auto target = fx::test::makeTarget(name);
        TEST_ASSERT_NOT_NULL_MESSAGE(target.get(), name);
        const fx::test::RenderResult result = fx::test::render(input, scenario, *target);
        TEST_ASSERT_EQUAL_size_t(input.size(), result.output.size());
        TEST_ASSERT_FALSE_MESSAGE(fx::test::containsNanOrInf(result.output), name);
        TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(result.output) > 0.0f, name);
    }
}

// ---- T9c: box-plain is box without the tape character: its repeats hold their pitch, box's waver.

// A steady tone into the delay at FEEDBACK 0: from the first repeat on, the output is the tone through the moving tape.
const char* const STEADY_TONE_SCENARIO = "length 3\ninput sine 1000 level 0.3\nset SEND 1\nset TIME 0.3\nset LEVEL 1\n";
constexpr float PITCH_FROM_SECONDS = 0.5f;
constexpr float PITCH_WINDOW_SECONDS = 0.05f;
// A delayed sine without wobble: the zero-crossing estimate of its pitch is steady to far below this.
constexpr double STEADY_PITCH_SPREAD_HZ = 0.01;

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

void testBoxPlainHoldsThePitchOfItsRepeats() {
    const double plain = pitchSpreadHz(fx::test::BOX_PLAIN_TARGET_NAME);
    if (!(plain < STEADY_PITCH_SPREAD_HZ))
        failWithLimit("box-plain's pitch spreads over Hz", plain, STEADY_PITCH_SPREAD_HZ);
}

void testBoxWaversThePitchOfItsRepeats() {
    const double box = pitchSpreadHz(fx::test::BOX_TARGET_NAME);
    if (!(box > STEADY_PITCH_SPREAD_HZ)) failWithLimit("box's pitch spreads over Hz", box, STEADY_PITCH_SPREAD_HZ);
}

// ---- T10 criterion 22: box-linear and box-hermite are box read with each interpolation.

// A 10 kHz tone into the delay at FEEDBACK 0: with the wobble the read falls between frames, where the Hermite read
// keeps more of it (the number is the level-2 test's; here only the sign).
const char* const HIGH_TONE_SCENARIO = "length 3\ninput sine 10000 level 0.3\nset SEND 1\nset TIME 0.3\nset LEVEL 1\n";
constexpr float REPEATS_FROM_SECONDS = 1.0f;

double repeatsRms(const char* targetName) {
    const Signal output = renderedThrough(targetName, parsed(HIGH_TONE_SCENARIO));
    const size_t from = fx::test::framesFor(REPEATS_FROM_SECONDS);
    return static_cast<double>(fx::test::rms(fx::test::slice(output, from, output.size() - from)));
}

void testBoxHermiteRepeatsAHighToneLouderThanBoxLinear() {
    const double linear = repeatsRms(fx::test::BOX_LINEAR_TARGET_NAME);
    const double hermite = repeatsRms(fx::test::BOX_HERMITE_TARGET_NAME);
    if (!(hermite > linear))
        fx::test::failWith("box-hermite repeats 10 kHz at an RMS of %.6f, box-linear at %.6f", hermite, linear);
}

// The repeats with a voice, a glide of TIME and FEEDBACK, so the read falls between frames and the loop repeats it.
const char* const GLIDING_VOWEL_SCENARIO =
    "length 2\ninput vowel 220 at 0 for 1\nset SEND 1\nset TIME 0.2\nset LEVEL 1\nset FEEDBACK 0.7\n"
    "move TIME to 0.4 at 0.5 over 1\n";

// box follows the configured interpolation, so it is the target of that interpolation, sample for sample.
void testBoxIsTheTargetOfTheConfiguredInterpolation() {
    const char* configured = fx::delay::DELAY_INTERPOLATION == fx::delay::DelayInterpolation::Hermite
                                 ? fx::test::BOX_HERMITE_TARGET_NAME
                                 : fx::test::BOX_LINEAR_TARGET_NAME;
    const Scenario scenario = parsed(GLIDING_VOWEL_SCENARIO);
    const Signal box = renderedThrough(fx::test::BOX_TARGET_NAME, scenario);
    TEST_ASSERT_TRUE_MESSAGE(box == renderedThrough(configured, scenario), configured);
    const char* other = configured == fx::test::BOX_LINEAR_TARGET_NAME ? fx::test::BOX_HERMITE_TARGET_NAME
                                                                        : fx::test::BOX_LINEAR_TARGET_NAME;
    TEST_ASSERT_FALSE_MESSAGE(box == renderedThrough(other, scenario), "the two interpolations render the same");
}

// T10 criteria 22 and 23: the example scenarios for choosing the interpolation, read from their files as `render`
// reads them (paths from the project root, where the tests run), render through both targets and differ.
const char* const INTERPOLATION_SCENARIO_PATHS[] = {
    "tools/render/examples/interpolation-time-glide.scenario",
    "tools/render/examples/tape-character-chaos.scenario",
    "tools/render/examples/tape-character-count.scenario",
    "tools/render/examples/tape-character-feedback.scenario",
};

Signal renderedFromFile(const char* targetName, const Scenario& scenario, const Signal& input) {
    const auto target = fx::test::makeTarget(targetName);
    TEST_ASSERT_NOT_NULL_MESSAGE(target.get(), targetName);
    return fx::test::render(input, scenario, *target).output;
}

void testTheInterpolationExamplesRenderThroughBothInterpolationsAndDiffer() {
    for (const char* path : INTERPOLATION_SCENARIO_PATHS) {
        const auto read = fx::test::readScenario(path);
        if (!std::holds_alternative<Scenario>(read))
            fx::test::failWith("%s: %s", path, fx::test::describe(std::get<fx::test::ScenarioError>(read)).c_str());
        const Scenario& scenario = std::get<Scenario>(read);
        const std::optional<Signal> input = fx::test::buildInput(scenario);
        TEST_ASSERT_TRUE_MESSAGE(input.has_value(), path);
        TEST_ASSERT_EQUAL_size_t_MESSAGE(fx::test::framesFor(fx::test::lengthSeconds(scenario)), input->size(), path);
        const Signal linear = renderedFromFile(fx::test::BOX_LINEAR_TARGET_NAME, scenario, *input);
        const Signal hermite = renderedFromFile(fx::test::BOX_HERMITE_TARGET_NAME, scenario, *input);
        for (const Signal* output : {&linear, &hermite}) {
            TEST_ASSERT_EQUAL_size_t_MESSAGE(input->size(), output->size(), path);
            TEST_ASSERT_FALSE_MESSAGE(fx::test::containsNanOrInf(*output), path);
        }
        TEST_ASSERT_FALSE_MESSAGE(linear == hermite, path);
    }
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
    RUN_TEST(testWithoutTargetArgumentTheScenarioTargetPlays);
    RUN_TEST(testTheTargetArgumentReplacesTheScenarioTarget);
    RUN_TEST(testAnUnknownTargetArgumentGivesAOneLineErrorAndThenTheUsage);
    RUN_TEST(testAnUnknownScenarioTargetGivesAOneLineError);
    RUN_TEST(testBoxIsATarget);
    RUN_TEST(testAScenarioWithTheBoxTargetRendersAsLongAsTheInputWithoutNanOrInf);
    RUN_TEST(testEveryListeningTargetRendersWithoutNanOrInf);
    RUN_TEST(testBoxPlainHoldsThePitchOfItsRepeats);
    RUN_TEST(testBoxWaversThePitchOfItsRepeats);
    RUN_TEST(testBoxHermiteRepeatsAHighToneLouderThanBoxLinear);
    RUN_TEST(testBoxIsTheTargetOfTheConfiguredInterpolation);
    RUN_TEST(testTheInterpolationExamplesRenderThroughBothInterpolationsAndDiffer);
    RUN_TEST(testProcessInBlocksGivesTheFixedPanelBeforeEveryBlockAndWholeBlocks);
    RUN_TEST(testASampleTheTargetDoesNotWriteShowsUpAsNan);
    RUN_TEST(testProcessInBlocksAsksForThePanelAtEachBlockStartFrame);
}
