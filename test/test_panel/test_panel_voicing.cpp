#include <unity.h>

#include <initializer_list>

#include "effects/fx_parameters.h"
#include "fx_config.h"
#include "panel/panel_state.h"
#include "panel/panel_voicing.h"

using fx::delay::TIME_AT_KNOB_MAX_MS;
using fx::delay::TIME_AT_KNOB_MIN_MS;
using fx::panel::PanelState;

namespace {
// A few float roundings of times up to 3000 ms; far below one frame (0.023 ms).
constexpr float DELAY_MS_TOLERANCE = 0.01f;
constexpr float HALF = 0.5f;
constexpr float QUARTER = 0.25f;

fx::effects::FxParameters parametersAt(float send, float time) {
    PanelState panel;
    panel.send = send;
    panel.time = time;
    return fx::panel::parametersFor(panel);
}

void assertExactly(float expected, float actual) {
    TEST_ASSERT_EQUAL_FLOAT(expected, actual);
    TEST_ASSERT_TRUE_MESSAGE(expected == actual, "close, but not exact");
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
}
