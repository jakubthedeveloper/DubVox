#include <unity.h>

#include <cstring>

#include "device/bench_cases.h"
#include "panel/panel_state.h"

using namespace fx::device;
using fx::panel::DelayMode;
using fx::panel::PanelState;

namespace {
// Knob settings are copied from the table in the brief, so a change of the table shows here.
const BenchCaseDefinition& caseNamed(const char* name) {
    for (const BenchCaseDefinition& definition : benchCases()) {
        if (std::strcmp(definition.name, name) == 0) return definition;
    }
    TEST_FAIL_MESSAGE("no such bench case");
    return benchCases()[0];
}

void assertPanel(float send, float time, float feedback, float level, float tone, float space, DelayMode mode,
                 const PanelState& panel) {
    TEST_ASSERT_EQUAL_FLOAT(send, panel.send);
    TEST_ASSERT_EQUAL_FLOAT(time, panel.time);
    TEST_ASSERT_EQUAL_FLOAT(feedback, panel.feedback);
    TEST_ASSERT_EQUAL_FLOAT(level, panel.level);
    TEST_ASSERT_EQUAL_FLOAT(tone, panel.tone);
    TEST_ASSERT_EQUAL_FLOAT(space, panel.space);
    TEST_ASSERT_EQUAL_FLOAT(fx::panel::PEDAL_UNPLUGGED, panel.pedal);
    TEST_ASSERT_TRUE(mode == panel.mode);
}

void assertParts(const BenchCaseDefinition& definition, BenchInput warmUp, float warmUpSeconds, BenchInput timed,
                 float timedSeconds, bool tapeCharacter, bool timeJumps) {
    TEST_ASSERT_TRUE(warmUp == definition.warmUpInput);
    TEST_ASSERT_EQUAL_FLOAT(warmUpSeconds, definition.warmUpSeconds);
    TEST_ASSERT_TRUE(timed == definition.timedInput);
    TEST_ASSERT_EQUAL_FLOAT(timedSeconds, definition.timedSeconds);
    TEST_ASSERT_EQUAL(tapeCharacter, definition.tapeCharacter);
    TEST_ASSERT_EQUAL(timeJumps, definition.timeJumps);
}

void testTableHoldsTheSixCasesInOrder() {
    const char* const names[] = {"silent", "typical", "plain", "loud", "tail", "glide"};
    TEST_ASSERT_EQUAL(6, benchCases().size());
    for (size_t i = 0; i < benchCases().size(); ++i) TEST_ASSERT_EQUAL_STRING(names[i], benchCases()[i].name);
}

void testSilentCaseIsTheDefaultPanelOverTenSecondsOfSilence() {
    const auto& definition = caseNamed("silent");
    assertPanel(0, 0, 0, 0, 0, 0, DelayMode::Song, definition.panel);
    assertParts(definition, BenchInput::Silence, 0, BenchInput::Silence, 10, true, false);
}

void testTypicalCaseIsAVowelThroughTheTypicalPanel() {
    const auto& definition = caseNamed("typical");
    assertPanel(0.7f, 0.4f, 0, 0.8f, 0.5f, 0.6f, DelayMode::Song, definition.panel);
    assertParts(definition, BenchInput::Silence, 0, BenchInput::Vowel, 10, true, false);
}

void testPlainCaseIsTypicalWithoutTheTapeCharacter() {
    const auto& definition = caseNamed("plain");
    assertPanel(0.7f, 0.4f, 0, 0.8f, 0.5f, 0.6f, DelayMode::Song, definition.panel);
    assertParts(definition, BenchInput::Silence, 0, BenchInput::Vowel, 10, false, false);
}

void testLoudCaseIsNoiseThroughChaosAtFullFeedback() {
    const auto& definition = caseNamed("loud");
    assertPanel(1, 0.7f, 1, 1, 1, 1, DelayMode::Chaos, definition.panel);
    assertParts(definition, BenchInput::Silence, 0, BenchInput::Noise, 10, true, false);
}

void testTailCaseIsThirtySecondsOfSilenceAfterAVowelWarmUp() {
    const auto& definition = caseNamed("tail");
    assertPanel(1, 0.4f, 0, 1, 0, 1, DelayMode::Song, definition.panel);
    assertParts(definition, BenchInput::Vowel, 2, BenchInput::Silence, 30, true, false);
}

void testGlideCaseIsTypicalWithHalfFeedbackAndJumpingTime() {
    const auto& definition = caseNamed("glide");
    assertPanel(0.7f, 0.4f, 0.5f, 0.8f, 0.5f, 0.6f, DelayMode::Song, definition.panel);
    assertParts(definition, BenchInput::Vowel, 2, BenchInput::Vowel, 10, true, true);
}

void testPanelIsUnchangedInEveryCaseButGlide() {
    for (const BenchCaseDefinition& definition : benchCases()) {
        if (definition.timeJumps) continue;
        for (size_t block : {size_t{0}, size_t{1378}, size_t{2756}, size_t{100000}}) {
            const PanelState panel = panelForBlock(definition, block);
            assertPanel(definition.panel.send, definition.panel.time, definition.panel.feedback,
                        definition.panel.level, definition.panel.tone, definition.panel.space, definition.panel.mode,
                        panel);
        }
    }
}

void testGlideTimeJumpsEveryTwoSecondsStartingAtZero() {
    const auto& definition = caseNamed("glide");
    TEST_ASSERT_EQUAL_FLOAT(0.0f, panelForBlock(definition, 0).time);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, panelForBlock(definition, 1377).time);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, panelForBlock(definition, 1378).time);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, panelForBlock(definition, 2755).time);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, panelForBlock(definition, 2756).time);
}

void testGlideKeepsEveryOtherKnobOfItsPanel() {
    const auto& definition = caseNamed("glide");
    const PanelState panel = panelForBlock(definition, 1500);
    assertPanel(definition.panel.send, 1.0f, definition.panel.feedback, definition.panel.level, definition.panel.tone,
                definition.panel.space, definition.panel.mode, panel);
}

void testWholeBlocksOfTwoSecondsAreOneGlideJump() { TEST_ASSERT_EQUAL(1378, blocksFor(2.0f)); }
void testWholeBlocksOfTenSecondsDropThePartialLastBlock() { TEST_ASSERT_EQUAL(6890, blocksFor(10.0f)); }
void testWholeBlocksOfThirtySeconds() { TEST_ASSERT_EQUAL(20671, blocksFor(30.0f)); }
void testNoSecondsAreNoBlocks() { TEST_ASSERT_EQUAL(0, blocksFor(0.0f)); }
}  // namespace

void runBenchCasesTests() {
    RUN_TEST(testTableHoldsTheSixCasesInOrder);
    RUN_TEST(testSilentCaseIsTheDefaultPanelOverTenSecondsOfSilence);
    RUN_TEST(testTypicalCaseIsAVowelThroughTheTypicalPanel);
    RUN_TEST(testPlainCaseIsTypicalWithoutTheTapeCharacter);
    RUN_TEST(testLoudCaseIsNoiseThroughChaosAtFullFeedback);
    RUN_TEST(testTailCaseIsThirtySecondsOfSilenceAfterAVowelWarmUp);
    RUN_TEST(testGlideCaseIsTypicalWithHalfFeedbackAndJumpingTime);
    RUN_TEST(testPanelIsUnchangedInEveryCaseButGlide);
    RUN_TEST(testGlideTimeJumpsEveryTwoSecondsStartingAtZero);
    RUN_TEST(testGlideKeepsEveryOtherKnobOfItsPanel);
    RUN_TEST(testWholeBlocksOfTwoSecondsAreOneGlideJump);
    RUN_TEST(testWholeBlocksOfTenSecondsDropThePartialLastBlock);
    RUN_TEST(testWholeBlocksOfThirtySeconds);
    RUN_TEST(testNoSecondsAreNoBlocks);
}
