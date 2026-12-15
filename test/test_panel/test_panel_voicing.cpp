#include <unity.h>

#include <cmath>
#include <cstddef>
#include <initializer_list>

#include "effects/fx_parameters.h"
#include "fx_config.h"
#include "panel/panel_state.h"
#include "panel/panel_voicing.h"

using fx::delay::TIME_AT_KNOB_MAX_MS;
using fx::delay::TIME_AT_KNOB_MIN_MS;
using fx::tone::TONE_AT_KNOB_MAX_HZ;
using fx::tone::TONE_AT_KNOB_MIN_HZ;
using fx::plate::PLATE_DECAY_AT_SPACE_MAX_S;
using fx::plate::PLATE_DECAY_AT_SPACE_MIN_S;
using fx::panel::PanelState;

namespace {
// A few float roundings of times up to 3000 ms; far below one frame (0.023 ms).
constexpr float DELAY_MS_TOLERANCE = 0.01f;
constexpr float HALF = 0.5f;
constexpr float QUARTER = 0.25f;
// powf and a division in float: a few float roundings, about 1e-7 each.
constexpr float CURVE_RELATIVE_TOLERANCE = 1e-5f;
constexpr size_t CURVE_STEPS = 11;

fx::effects::FxParameters parametersAt(float send, float time) {
    PanelState panel;
    panel.send = send;
    panel.time = time;
    return fx::panel::parametersFor(panel);
}

fx::effects::FxParameters parametersWith(void (*setKnob)(PanelState&, float), float position) {
    PanelState panel;
    setKnob(panel, position);
    return fx::panel::parametersFor(panel);
}

fx::effects::FxParameters parametersAtLevel(float level) {
    return parametersWith([](PanelState& panel, float position) { panel.level = position; }, level);
}

fx::effects::FxParameters parametersAtTone(float tone) {
    return parametersWith([](PanelState& panel, float position) { panel.tone = position; }, tone);
}

fx::effects::FxParameters parametersAtSpace(float space) {
    return parametersWith([](PanelState& panel, float position) { panel.space = position; }, space);
}

void assertExactly(float expected, float actual) {
    TEST_ASSERT_EQUAL_FLOAT(expected, actual);
    TEST_ASSERT_TRUE_MESSAGE(expected == actual, "close, but not exact");
}

void assertWithinRelativeTolerance(double expected, float actual) {
    TEST_ASSERT_FLOAT_WITHIN(CURVE_RELATIVE_TOLERANCE * static_cast<float>(std::fabs(expected)),
                             static_cast<float>(expected), actual);
}

// min * (max / min) ^ knob, computed independently of the core, in double.
double onExponentialCurveInDouble(float knob, float atKnobMin, float atKnobMax) {
    const double min = static_cast<double>(atKnobMin);
    return min * std::pow(static_cast<double>(atKnobMax) / min, static_cast<double>(knob));
}

float curveKnob(size_t step) { return static_cast<float>(step) / static_cast<float>(CURVE_STEPS - 1); }

void testTheExponentialCurveIsExactAtBothEndsWhicheverEndIsLarger() {
    using fx::panel::onExponentialCurve;
    assertExactly(TONE_AT_KNOB_MIN_HZ, onExponentialCurve(0.0f, TONE_AT_KNOB_MIN_HZ, TONE_AT_KNOB_MAX_HZ));
    assertExactly(TONE_AT_KNOB_MAX_HZ, onExponentialCurve(1.0f, TONE_AT_KNOB_MIN_HZ, TONE_AT_KNOB_MAX_HZ));
    assertExactly(TONE_AT_KNOB_MAX_HZ, onExponentialCurve(0.0f, TONE_AT_KNOB_MAX_HZ, TONE_AT_KNOB_MIN_HZ));
    assertExactly(TONE_AT_KNOB_MIN_HZ, onExponentialCurve(1.0f, TONE_AT_KNOB_MAX_HZ, TONE_AT_KNOB_MIN_HZ));
}

void testTheExponentialCurveHasAnEqualRatioPerTurn() {
    for (size_t step = 0; step < CURVE_STEPS; ++step) {
        const float knob = curveKnob(step);
        const double expected = onExponentialCurveInDouble(knob, TONE_AT_KNOB_MIN_HZ, TONE_AT_KNOB_MAX_HZ);
        const float actual = fx::panel::onExponentialCurve(knob, TONE_AT_KNOB_MIN_HZ, TONE_AT_KNOB_MAX_HZ);
        assertWithinRelativeTolerance(expected, actual);
    }
}

void testTheExponentialCurveRisesOrFallsMonotonically() {
    for (size_t step = 1; step < CURVE_STEPS; ++step) {
        const float before = curveKnob(step - 1);
        const float after = curveKnob(step);
        TEST_ASSERT_TRUE(fx::panel::onExponentialCurve(after, TONE_AT_KNOB_MIN_HZ, TONE_AT_KNOB_MAX_HZ) >
                         fx::panel::onExponentialCurve(before, TONE_AT_KNOB_MIN_HZ, TONE_AT_KNOB_MAX_HZ));
        TEST_ASSERT_TRUE(fx::panel::onExponentialCurve(after, TONE_AT_KNOB_MAX_HZ, TONE_AT_KNOB_MIN_HZ) <
                         fx::panel::onExponentialCurve(before, TONE_AT_KNOB_MAX_HZ, TONE_AT_KNOB_MIN_HZ));
    }
}

void testTheDelayLevelIsZeroAtLevelZeroAndTheMaximumAtLevelOne() {
    assertExactly(0.0f, parametersAtLevel(0.0f).delayLevel);
    assertExactly(fx::delay::DELAY_LEVEL_MAX, parametersAtLevel(1.0f).delayLevel);
}

void testTheDelayLevelRisesWithTheLevelKnob() {
    for (size_t step = 0; step + 1 < CURVE_STEPS; ++step) {
        const float before = static_cast<float>(step) / static_cast<float>(CURVE_STEPS - 1);
        const float after = static_cast<float>(step + 1) / static_cast<float>(CURVE_STEPS - 1);
        TEST_ASSERT_TRUE(parametersAtLevel(after).delayLevel > parametersAtLevel(before).delayLevel);
    }
}

void testTheToneIsExactlyFlatAtToneZeroAndTheHighpassAloneAtToneOne() {
    assertExactly(0.0f, parametersAtTone(0.0f).toneAmount);
    assertExactly(1.0f, parametersAtTone(1.0f).toneAmount);
    assertExactly(TONE_AT_KNOB_MAX_HZ, parametersAtTone(1.0f).toneHz);
}

void testTheToneCornerRisesWithTheToneKnob() {
    for (size_t step = 0; step + 1 < CURVE_STEPS; ++step) {
        const float before = static_cast<float>(step) / static_cast<float>(CURVE_STEPS - 1);
        const float after = static_cast<float>(step + 1) / static_cast<float>(CURVE_STEPS - 1);
        TEST_ASSERT_TRUE(parametersAtTone(after).toneHz > parametersAtTone(before).toneHz);
        TEST_ASSERT_TRUE(parametersAtTone(after).toneAmount > parametersAtTone(before).toneAmount);
    }
}

void testTheReverbLevelIsTheSpaceKnob() {
    for (float space : {0.0f, HALF, 1.0f}) assertExactly(space, parametersAtSpace(space).reverbLevel);
}

void testTheReverbDecayIsExactAtBothEndsOfTheSpaceKnob() {
    assertExactly(PLATE_DECAY_AT_SPACE_MIN_S, parametersAtSpace(0.0f).reverbDecaySeconds);
    assertExactly(PLATE_DECAY_AT_SPACE_MAX_S, parametersAtSpace(1.0f).reverbDecaySeconds);
}

void testTheStraightLineIsExactAtBothEndsWhenTheLongTimeIsAtTheKnobMinimum() {
    // SPEED later: the two TIME constants swapped.
    assertExactly(TIME_AT_KNOB_MAX_MS, fx::panel::onStraightLine(0.0f, TIME_AT_KNOB_MAX_MS, TIME_AT_KNOB_MIN_MS));
    assertExactly(TIME_AT_KNOB_MIN_MS, fx::panel::onStraightLine(1.0f, TIME_AT_KNOB_MAX_MS, TIME_AT_KNOB_MIN_MS));
}

void testTheSendGainIsTheSendKnob() {
    for (float send : {0.0f, HALF, 1.0f}) assertExactly(send, parametersAt(send, 0.0f).sendGain);
}

void testTheDelayTimeIsExactAtBothEndsOfTheTimeKnob() {
    assertExactly(TIME_AT_KNOB_MIN_MS, parametersAt(0.0f, 0.0f).delayMs);
    assertExactly(TIME_AT_KNOB_MAX_MS, parametersAt(0.0f, 1.0f).delayMs);
}

void testTheDelayTimeIsOnTheStraightLineBetweenTheEnds() {
    for (float time : {QUARTER, HALF}) {
        const double atMin = static_cast<double>(TIME_AT_KNOB_MIN_MS);
        const double atMax = static_cast<double>(TIME_AT_KNOB_MAX_MS);
        const double expected = atMin + static_cast<double>(time) * (atMax - atMin);
        TEST_ASSERT_FLOAT_WITHIN(DELAY_MS_TOLERANCE, static_cast<float>(expected), parametersAt(0.0f, time).delayMs);
    }
}
}  // namespace

void runPanelVoicingTests() {
    RUN_TEST(testTheSendGainIsTheSendKnob);
    RUN_TEST(testTheDelayTimeIsExactAtBothEndsOfTheTimeKnob);
    RUN_TEST(testTheDelayTimeIsOnTheStraightLineBetweenTheEnds);
    RUN_TEST(testTheStraightLineIsExactAtBothEndsWhenTheLongTimeIsAtTheKnobMinimum);
    RUN_TEST(testTheExponentialCurveIsExactAtBothEndsWhicheverEndIsLarger);
    RUN_TEST(testTheExponentialCurveHasAnEqualRatioPerTurn);
    RUN_TEST(testTheExponentialCurveRisesOrFallsMonotonically);
    RUN_TEST(testTheDelayLevelIsZeroAtLevelZeroAndTheMaximumAtLevelOne);
    RUN_TEST(testTheDelayLevelRisesWithTheLevelKnob);
    RUN_TEST(testTheToneIsExactlyFlatAtToneZeroAndTheHighpassAloneAtToneOne);
    RUN_TEST(testTheToneCornerRisesWithTheToneKnob);
    RUN_TEST(testTheReverbLevelIsTheSpaceKnob);
    RUN_TEST(testTheReverbDecayIsExactAtBothEndsOfTheSpaceKnob);
}
