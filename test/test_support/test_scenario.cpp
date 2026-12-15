#include <unity.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <variant>

#include "analyzers.h"
#include "audio_signal.h"
#include "generators.h"
#include "scenario.h"
#include "test_artifacts.h"
#include "wav_file.h"

using fx::test::framesFor;
using fx::panel::DelayMode;
using fx::panel::PanelState;
using fx::test::Scenario;
using fx::test::ScenarioError;

namespace {
// Values go through float parsing and a straight-line interpolation.
constexpr float PANEL_TOLERANCE = 1e-6f;
// A sine or file of level 0.5 is present when its peak is above this; the margin is for sample positions.
constexpr float AUDIBLE_PEAK = 0.4f;

const char* const EXAMPLE_SCENARIO =
    "# A sung \"ah\" at 220 Hz, TIME turned up while the repeats play.\n"
    "length 6\n"
    "target bypass\n"
    "input vowel 220 at 0.2 for 1.5\n"
    "set SEND 0.7\n"
    "set FEEDBACK 0.5\n"
    "set TIME 0.3\n"
    "move TIME to 0.8 at 2.5 over 1.0\n"
    "set MODE CHAOS at 4.5\n";

Scenario parsed(const std::string& text) {
    const auto result = fx::test::parseScenario(text, "");
    if (const auto* error = std::get_if<ScenarioError>(&result)) {
        TEST_FAIL_MESSAGE(fx::test::describe(*error).c_str());
    }
    return std::get<Scenario>(result);
}

void assertErrorAtLine(int line, const std::string& text) {
    const auto result = fx::test::parseScenario(text, "");
    const auto* error = std::get_if<ScenarioError>(&result);
    TEST_ASSERT_NOT_NULL_MESSAGE(error, text.c_str());
    TEST_ASSERT_EQUAL_INT_MESSAGE(line, error->line, text.c_str());
    TEST_ASSERT_FALSE_MESSAGE(error->message.empty(), text.c_str());
}

void assertPanel(const PanelState& panel, float send, float time, float feedback, DelayMode mode) {
    TEST_ASSERT_FLOAT_WITHIN(PANEL_TOLERANCE, send, panel.send);
    TEST_ASSERT_FLOAT_WITHIN(PANEL_TOLERANCE, time, panel.time);
    TEST_ASSERT_FLOAT_WITHIN(PANEL_TOLERANCE, feedback, panel.feedback);
    TEST_ASSERT_FLOAT_WITHIN(PANEL_TOLERANCE, 0.0f, panel.level);
    TEST_ASSERT_FLOAT_WITHIN(PANEL_TOLERANCE, 0.0f, panel.tone);
    TEST_ASSERT_FLOAT_WITHIN(PANEL_TOLERANCE, 0.0f, panel.space);
    TEST_ASSERT_FLOAT_WITHIN(PANEL_TOLERANCE, 1.0f, panel.pedal);
    TEST_ASSERT_TRUE(mode == panel.mode);
}

std::string artifactPath(const std::string& name) { return fx::test::artifactsDirectory() + "/" + name; }

void testTheExampleScenarioParsesAndTheKnobsFollowIt() {
    const Scenario scenario = parsed(EXAMPLE_SCENARIO);

    TEST_ASSERT_EQUAL_FLOAT(6.0f, fx::test::lengthSeconds(scenario));
    TEST_ASSERT_EQUAL_STRING("bypass", fx::test::targetName(scenario).c_str());
    TEST_ASSERT_EQUAL_size_t(1, scenario.inputs.size());
    assertPanel(fx::test::panelAt(scenario, 0.0f), 0.7f, 0.3f, 0.5f, DelayMode::Song);
    assertPanel(fx::test::panelAt(scenario, 2.5f), 0.7f, 0.3f, 0.5f, DelayMode::Song);
    assertPanel(fx::test::panelAt(scenario, 3.0f), 0.7f, 0.55f, 0.5f, DelayMode::Song);
    assertPanel(fx::test::panelAt(scenario, 3.5f), 0.7f, 0.8f, 0.5f, DelayMode::Song);
    assertPanel(fx::test::panelAt(scenario, 4.5f), 0.7f, 0.8f, 0.5f, DelayMode::Chaos);
    assertPanel(fx::test::panelAt(scenario, 5.9f), 0.7f, 0.8f, 0.5f, DelayMode::Chaos);
}

void testLevelAndToneAreControls() {
    const Scenario scenario = parsed("length 4\ninput sine 440\nset LEVEL 0.8\nmove TONE to 1 at 1 over 2\n");

    TEST_ASSERT_FLOAT_WITHIN(PANEL_TOLERANCE, 0.8f, fx::test::panelAt(scenario, 0.0f).level);
    TEST_ASSERT_FLOAT_WITHIN(PANEL_TOLERANCE, 0.0f, fx::test::panelAt(scenario, 0.5f).tone);
    TEST_ASSERT_FLOAT_WITHIN(PANEL_TOLERANCE, 0.5f, fx::test::panelAt(scenario, 2.0f).tone);
    TEST_ASSERT_FLOAT_WITHIN(PANEL_TOLERANCE, 1.0f, fx::test::panelAt(scenario, 3.5f).tone);
}

void testWithoutOtherStatementsTheTargetIsBypassAndThePanelIsAtItsDefaults() {
    const Scenario scenario = parsed("length 2\ninput sine 440\n");

    TEST_ASSERT_EQUAL_STRING("bypass", fx::test::targetName(scenario).c_str());
    assertPanel(fx::test::panelAt(scenario, 0.0f), 0.0f, 0.0f, 0.0f, DelayMode::Song);
    assertPanel(fx::test::panelAt(scenario, 1.9f), 0.0f, 0.0f, 0.0f, DelayMode::Song);
}

void testCommentsBlankLinesAndWhitespaceAreIgnoredAndOptionsComeInAnyOrder() {
    const Scenario tidy = parsed("length 2\ninput vowel 220 at 0.5 for 1 level 0.25\nset SEND 0.4\n");
    const Scenario messy = parsed("  # a comment\n\n\tlength\t2   # trailing comment\n"
                                  "input vowel 220 level 0.25 for 1 at 0.5   \n\t\nset  SEND\t0.4  \n");

    TEST_ASSERT_EQUAL_FLOAT(0.5f, messy.inputs[0].startSeconds);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, *messy.inputs[0].lastsSeconds);
    TEST_ASSERT_EQUAL_FLOAT(0.25f, messy.inputs[0].level);
    TEST_ASSERT_EQUAL_FLOAT(220.0f, messy.inputs[0].firstNumber);
    TEST_ASSERT_EQUAL_FLOAT(fx::test::panelAt(tidy, 1.0f).send, fx::test::panelAt(messy, 1.0f).send);
}

const std::string HEAD = "length 6\ninput sine 440\n";

void testProblemUnknownKeyword() { assertErrorAtLine(3, HEAD + "wobble SEND 1\n"); }
void testProblemUnknownControl() { assertErrorAtLine(3, HEAD + "set TIMR 0.5\n"); }
void testProblemSettingARetiredKnob() { assertErrorAtLine(3, HEAD + "set FILTER 0.5\n"); }
void testProblemMovingARetiredKnob() { assertErrorAtLine(3, HEAD + "move FOCUS to 1 at 1 over 1\n"); }
void testProblemKnobValueAboveOne() { assertErrorAtLine(3, HEAD + "set SEND 1.5\n"); }
void testProblemNegativeAt() { assertErrorAtLine(3, HEAD + "set SEND 0.5 at -1\n"); }
void testProblemWordWhereANumberIsNeeded() { assertErrorAtLine(3, HEAD + "set SEND high\n"); }
void testProblemNumberGivenToMode() { assertErrorAtLine(3, HEAD + "set MODE 1\n"); }
void testProblemMoveOfMode() { assertErrorAtLine(3, HEAD + "move MODE to CHAOS at 1 over 1\n"); }
void testProblemExtraWord() { assertErrorAtLine(3, HEAD + "set SEND 0.5 extra\n"); }
void testProblemMissingWord() { assertErrorAtLine(3, HEAD + "set SEND\n"); }
void testProblemMoveOverZero() { assertErrorAtLine(3, HEAD + "move SEND to 1 at 1 over 0\n"); }
void testProblemUnknownInputKind() { assertErrorAtLine(3, HEAD + "input theremin 440\n"); }
void testProblemUnknownTarget() { assertErrorAtLine(3, HEAD + "target no-such-target\n"); }
void testProblemNegativeFor() { assertErrorAtLine(3, HEAD + "input sine 440 for -1\n"); }
void testProblemMissingInputArgument() { assertErrorAtLine(3, HEAD + "input sine\n"); }
void testProblemInstrumentBelowItsLowestFundamental() { assertErrorAtLine(3, HEAD + "input vowel 10\n"); }
void testProblemLengthZero() { assertErrorAtLine(1, "length 0\ninput sine 440\n"); }
void testProblemLengthAboveTheLimit() { assertErrorAtLine(1, "length 121\ninput sine 440\n"); }
void testProblemTwoLengths() { assertErrorAtLine(3, HEAD + "length 5\n"); }

void testTwoTargetStatementsAreReportedAtTheSecond() {
    assertErrorAtLine(4, "length 6\ninput sine 440\ntarget bypass\ntarget bypass\n");
}

void testAMissingLengthOrInputIsAnErrorOfTheWholeFile() {
    assertErrorAtLine(0, "input sine 440\n");
    assertErrorAtLine(0, "length 6\n");
}

void testASetInsideAMoveOfTheSameControlCollides() {
    assertErrorAtLine(4, HEAD + "move TIME to 1 at 1 over 2\nset TIME 0 at 2\n");
}

void testOverlappingMovesOfTheSameControlCollide() {
    assertErrorAtLine(4, HEAD + "move TIME to 1 at 1 over 2\nmove TIME to 0 at 2 over 2\n");
}

void testTwoSetsOfTheSameControlAtOneTimeCollide() {
    assertErrorAtLine(4, HEAD + "set TIME 0.2 at 1\nset TIME 0.3 at 1\n");
}

void testASetAndAMoveOfTheSameControlStartingAtOneTimeCollide() {
    assertErrorAtLine(4, HEAD + "set TIME 0 at 1\nmove TIME to 1 at 1 over 1\n");
}

void testMovesThatTouchAtOneInstantDoNotCollide() {
    const auto result = fx::test::parseScenario(HEAD + "move TIME to 1 at 1 over 1\nmove TIME to 0 at 2 over 1\n", "");
    TEST_ASSERT_TRUE(std::holds_alternative<Scenario>(result));
}

void testChangesOfDifferentControlsDoNotCollide() {
    const auto result = fx::test::parseScenario(HEAD + "move TIME to 1 at 1 over 2\nset SEND 1 at 2\n", "");
    TEST_ASSERT_TRUE(std::holds_alternative<Scenario>(result));
}

void testAChangeOrInputStartingAtOrAfterTheLengthIsReportedAtItsLine() {
    assertErrorAtLine(3, "length 6\ninput sine 440\nset SEND 1 at 6\n");
    assertErrorAtLine(3, "length 6\ninput sine 440\nmove SEND to 1 at 7 over 1\n");
    assertErrorAtLine(2, "length 6\ninput sine 440 at 6\n");
}

void testReadScenarioOfAMissingFileIsAnError() {
    const auto result = fx::test::readScenario(artifactPath("no_such.scenario"));
    TEST_ASSERT_TRUE(std::holds_alternative<ScenarioError>(result));
}

void testAWavInputIsFoundRelativeToTheScenarioFile() {
    const std::string folder = artifactPath("scenario_folder");
    std::filesystem::create_directories(folder);
    TEST_ASSERT_TRUE(fx::test::writeWav(folder + "/tone.wav", fx::test::sine(100, 440.0f, 0.5f)));
    std::ofstream(folder + "/scene.scenario") << "length 1\ninput wav tone.wav\n";

    const auto result = fx::test::readScenario(folder + "/scene.scenario");
    TEST_ASSERT_TRUE(std::holds_alternative<Scenario>(result));
    const auto input = fx::test::buildInput(std::get<Scenario>(result));

    TEST_ASSERT_TRUE(input.has_value());
    TEST_ASSERT_GREATER_THAN_FLOAT(AUDIBLE_PEAK, fx::test::peak(*input));
}

void testAnImpulseLandsOnItsExactFrame() {
    const Scenario scenario = parsed("length 1\ninput impulse at 0.1 level 1\n");

    const auto input = fx::test::buildInput(scenario);

    TEST_ASSERT_TRUE(input.has_value());
    TEST_ASSERT_EQUAL_size_t(framesFor(1.0f), input->size());
    TEST_ASSERT_EQUAL_size_t(4410, framesFor(0.1f));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, (*input)[4409]);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, (*input)[4410]);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, (*input)[4411]);
}

void testTwoInputsAreSummed() {
    const Scenario scenario = parsed("length 1\ninput impulse at 0.1 level 1\ninput impulse at 0.1 level 0.25\n"
                                     "input impulse at 0.2 level 0.5\n");

    const auto input = fx::test::buildInput(scenario);

    TEST_ASSERT_TRUE(input.has_value());
    TEST_ASSERT_EQUAL_FLOAT(1.25f, (*input)[framesFor(0.1f)]);
    TEST_ASSERT_EQUAL_FLOAT(0.5f, (*input)[framesFor(0.2f)]);
}

void testAnInputRunningPastTheLengthIsCutAtTheEnd() {
    const Scenario scenario = parsed("length 1\ninput sine 440 at 0.5 for 10\n");

    const auto input = fx::test::buildInput(scenario);

    TEST_ASSERT_TRUE(input.has_value());
    TEST_ASSERT_EQUAL_size_t(framesFor(1.0f), input->size());
    TEST_ASSERT_GREATER_THAN_FLOAT(AUDIBLE_PEAK, fx::test::peak(fx::test::slice(*input, framesFor(0.9f), framesFor(0.1f))));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, fx::test::peak(fx::test::slice(*input, 0, framesFor(0.5f))));
}

std::string writeFileWith22050HzRate() {
    // A 22050 Hz mono 16-bit file with two samples, written byte by byte.
    const unsigned char file[] = {'R', 'I', 'F', 'F', 40, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 1, 0,
                                  0x22, 0x56, 0, 0, 0x44, 0xAC, 0, 0, 2, 0, 16, 0, 'd', 'a', 't', 'a', 4, 0, 0, 0, 1, 0, 2, 0};
    const std::string path = artifactPath("scenario_22k.wav");
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(file), sizeof(file));
    return path;
}

void testAWavInputWithAnotherSampleRateGivesNoInput() {
    const Scenario scenario = parsed("length 1\ninput wav " + writeFileWith22050HzRate() + "\n");
    TEST_ASSERT_FALSE(fx::test::buildInput(scenario).has_value());
}

void testAMissingWavFileGivesNoInput() {
    const Scenario scenario = parsed("length 1\ninput wav " + artifactPath("missing.wav") + "\n");
    TEST_ASSERT_FALSE(fx::test::buildInput(scenario).has_value());
}
}  // namespace

void runScenarioTests() {
    RUN_TEST(testTheExampleScenarioParsesAndTheKnobsFollowIt);
    RUN_TEST(testLevelAndToneAreControls);
    RUN_TEST(testWithoutOtherStatementsTheTargetIsBypassAndThePanelIsAtItsDefaults);
    RUN_TEST(testCommentsBlankLinesAndWhitespaceAreIgnoredAndOptionsComeInAnyOrder);
    RUN_TEST(testProblemUnknownKeyword);
    RUN_TEST(testProblemUnknownControl);
    RUN_TEST(testProblemSettingARetiredKnob);
    RUN_TEST(testProblemMovingARetiredKnob);
    RUN_TEST(testProblemKnobValueAboveOne);
    RUN_TEST(testProblemNegativeAt);
    RUN_TEST(testProblemWordWhereANumberIsNeeded);
    RUN_TEST(testProblemNumberGivenToMode);
    RUN_TEST(testProblemMoveOfMode);
    RUN_TEST(testProblemExtraWord);
    RUN_TEST(testProblemMissingWord);
    RUN_TEST(testProblemMoveOverZero);
    RUN_TEST(testProblemUnknownInputKind);
    RUN_TEST(testProblemUnknownTarget);
    RUN_TEST(testProblemNegativeFor);
    RUN_TEST(testProblemMissingInputArgument);
    RUN_TEST(testProblemInstrumentBelowItsLowestFundamental);
    RUN_TEST(testProblemLengthZero);
    RUN_TEST(testProblemLengthAboveTheLimit);
    RUN_TEST(testProblemTwoLengths);
    RUN_TEST(testTwoTargetStatementsAreReportedAtTheSecond);
    RUN_TEST(testAMissingLengthOrInputIsAnErrorOfTheWholeFile);
    RUN_TEST(testASetInsideAMoveOfTheSameControlCollides);
    RUN_TEST(testOverlappingMovesOfTheSameControlCollide);
    RUN_TEST(testTwoSetsOfTheSameControlAtOneTimeCollide);
    RUN_TEST(testASetAndAMoveOfTheSameControlStartingAtOneTimeCollide);
    RUN_TEST(testMovesThatTouchAtOneInstantDoNotCollide);
    RUN_TEST(testChangesOfDifferentControlsDoNotCollide);
    RUN_TEST(testAChangeOrInputStartingAtOrAfterTheLengthIsReportedAtItsLine);
    RUN_TEST(testReadScenarioOfAMissingFileIsAnError);
    RUN_TEST(testAWavInputIsFoundRelativeToTheScenarioFile);
    RUN_TEST(testAnImpulseLandsOnItsExactFrame);
    RUN_TEST(testTwoInputsAreSummed);
    RUN_TEST(testAnInputRunningPastTheLengthIsCutAtTheEnd);
    RUN_TEST(testAWavInputWithAnotherSampleRateGivesNoInput);
    RUN_TEST(testAMissingWavFileGivesNoInput);
}
