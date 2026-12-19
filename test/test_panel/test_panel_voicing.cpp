#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <limits>

#include "effects/fx_parameters.h"
#include "failure_messages.h"
#include "fx_config.h"
#include "panel/panel_state.h"
#include "panel/panel_voicing.h"

using fx::delay::CHAOS_FEEDBACK_MAX;
using fx::delay::DELAY_LEVEL_MAX;
using fx::delay::FEEDBACK_AT_SHARED_TOP;
using fx::delay::FEEDBACK_SHARED_KNOB_RANGE;
using fx::delay::LEVEL_CURVE_EXPONENT;
using fx::delay::PEDAL_MIN;
using fx::delay::SONG_FEEDBACK_MAX;
using fx::delay::TIME_AT_KNOB_MAX_MS;
using fx::delay::TIME_AT_KNOB_MIN_MS;
using fx::panel::DelayMode;
using fx::panel::PanelState;
using fx::plate::PLATE_DECAY_AT_SPACE_MAX_S;
using fx::plate::PLATE_DECAY_AT_SPACE_MIN_S;
using fx::plate::SPACE_LEVEL_CURVE_EXPONENT;
using fx::tone::TONE_AT_KNOB_MAX_HZ;
using fx::tone::TONE_AT_KNOB_MIN_HZ;

namespace {
constexpr float KNOB_MIN = 0.0f;
constexpr float KNOB_MAX = 1.0f;
constexpr float HALF = 0.5f;
// powf and a division in float: a few float roundings, about 1e-7 each.
constexpr float CURVE_RELATIVE_TOLERANCE = 1e-5f;
constexpr size_t CURVE_STEPS = 11;

// Knob steps for the strictly-rising checks, and the finer ones for the feedback.
constexpr size_t KNOB_STEPS = 256;
constexpr size_t FEEDBACK_STEPS = 1024;
// A few float roundings of a send, a level, a feedback or a time in ms.
constexpr float VALUE_TOLERANCE = 1e-5f;
constexpr float PEDAL_MINIMUM_FOR_THE_HELPER = 0.2f;
constexpr float SEND_FOR_THE_HELPER = 0.8f;
constexpr float SEND_BELOW_THE_PEDAL_MINIMUM = 0.1f;
constexpr float SEND_ABOVE_THE_PEDAL_MINIMUM_MIDWAY = 0.5f;
constexpr float SOME_SEND = 0.3f;
// The slope of the send curve changes by about 1.2 over half the knob: per step of 1/256 that is under 0.01 at the
// steepest point of the knee; a corner would be above 1.
constexpr float SEND_KNEE_MAX_SLOPE_CHANGE_PER_STEP = 0.02f;
// The step bound in test 6 allows for the rounding of the knob steps and of the float products.
constexpr float STEP_BOUND_ROUNDING = 1.01f;

fx::effects::FxParameters parametersWith(void (*setKnob)(PanelState&, float), float position) {
    PanelState panel;
    setKnob(panel, position);
    return fx::panel::parametersFor(panel);
}


fx::effects::FxParameters parametersAtSend(float send, float pedal) {
    PanelState panel;
    panel.send = send;
    panel.pedal = pedal;
    return fx::panel::parametersFor(panel);
}

fx::effects::FxParameters parametersAtTime(float time) {
    return parametersWith([](PanelState& panel, float position) { panel.time = position; }, time);
}

float feedbackAt(float knob, DelayMode mode) {
    PanelState panel;
    panel.feedback = knob;
    panel.mode = mode;
    return fx::panel::parametersFor(panel).feedback;
}

double geometricMeanOfTheTimeEnds() {
    return std::sqrt(static_cast<double>(TIME_AT_KNOB_MIN_MS) * static_cast<double>(TIME_AT_KNOB_MAX_MS));
}

float knobAtStep(size_t step, size_t steps) { return static_cast<float>(step) / static_cast<float>(steps); }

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
    assertExactly(TONE_AT_KNOB_MIN_HZ, onExponentialCurve(KNOB_MIN, TONE_AT_KNOB_MIN_HZ, TONE_AT_KNOB_MAX_HZ));
    assertExactly(TONE_AT_KNOB_MAX_HZ, onExponentialCurve(KNOB_MAX, TONE_AT_KNOB_MIN_HZ, TONE_AT_KNOB_MAX_HZ));
    assertExactly(TONE_AT_KNOB_MAX_HZ, onExponentialCurve(KNOB_MIN, TONE_AT_KNOB_MAX_HZ, TONE_AT_KNOB_MIN_HZ));
    assertExactly(TONE_AT_KNOB_MIN_HZ, onExponentialCurve(KNOB_MAX, TONE_AT_KNOB_MAX_HZ, TONE_AT_KNOB_MIN_HZ));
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

void testTheToneIsExactlyFlatAtToneZeroAndTheHighpassAloneAtToneOne() {
    assertExactly(0.0f, parametersAtTone(KNOB_MIN).toneAmount);
    assertExactly(1.0f, parametersAtTone(KNOB_MAX).toneAmount);
    assertExactly(TONE_AT_KNOB_MAX_HZ, parametersAtTone(KNOB_MAX).toneHz);
}

void testTheToneCornerRisesWithTheToneKnob() {
    for (size_t step = 0; step + 1 < CURVE_STEPS; ++step) {
        const float before = static_cast<float>(step) / static_cast<float>(CURVE_STEPS - 1);
        const float after = static_cast<float>(step + 1) / static_cast<float>(CURVE_STEPS - 1);
        TEST_ASSERT_TRUE(parametersAtTone(after).toneHz > parametersAtTone(before).toneHz);
        TEST_ASSERT_TRUE(parametersAtTone(after).toneAmount > parametersAtTone(before).toneAmount);
    }
}

void testTheReverbLevelIsZeroAtSpaceZeroAndFullAtSpaceOne() {
    assertExactly(0.0f, parametersAtSpace(KNOB_MIN).reverbLevel);
    assertExactly(1.0f, parametersAtSpace(KNOB_MAX).reverbLevel);
}

void testTheReverbLevelAtHalfTheKnobFollowsTheAudioTaper() {
    TEST_ASSERT_FLOAT_WITHIN(VALUE_TOLERANCE, std::pow(HALF, SPACE_LEVEL_CURVE_EXPONENT),
                             parametersAtSpace(HALF).reverbLevel);
}

void testTheReverbLevelRisesStrictlyOverTheWholeKnob() {
    for (size_t step = 0; step < KNOB_STEPS; ++step)
        TEST_ASSERT_TRUE(parametersAtSpace(knobAtStep(step + 1, KNOB_STEPS)).reverbLevel >
                         parametersAtSpace(knobAtStep(step, KNOB_STEPS)).reverbLevel);
}

// A knob reading outside 0..1, or NaN, still gives a reverb level the plate can take: none below, full above.
void testASpaceOutsideTheKnobOrNanGivesAReverbLevelBetweenNoneAndFull() {
    const float below[] = {-1.0f, -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()};
    const float above[] = {2.0f, std::numeric_limits<float>::infinity()};
    for (float space : below) assertExactly(0.0f, parametersAtSpace(space).reverbLevel);
    for (float space : above) assertExactly(1.0f, parametersAtSpace(space).reverbLevel);
}

// Trial (2026-12-18): SPACE sets only the level of the reverb; its length is always the longest.
void testTheReverbDecayIsTheLongestAtEverySpace() {
    for (float space : {KNOB_MIN, 0.25f, 0.5f, 0.75f, KNOB_MAX, -1.0f, 2.0f, std::numeric_limits<float>::quiet_NaN()})
        assertExactly(PLATE_DECAY_AT_SPACE_MAX_S, parametersAtSpace(space).reverbDecaySeconds);
}

// ================= The TONE resonance (2026-12-19) =================

float resonanceAtTone(float tone) {
    PanelState panel;
    panel.tone = tone;
    return fx::panel::parametersFor(panel).toneResonance;
}

void testTheToneResonanceIsExactlyZeroAtBothEndsOfTheKnob() {
    assertExactly(0.0f, resonanceAtTone(KNOB_MIN));
    assertExactly(0.0f, resonanceAtTone(KNOB_MAX));
}

void testTheToneResonanceIsFullInTheMiddleOfTheKnob() { TEST_ASSERT_FLOAT_WITHIN(VALUE_TOLERANCE, 1.0f, resonanceAtTone(HALF)); }

void testTheToneResonanceRisesToTheMiddleAndFallsAfterIt() {
    for (size_t step = 0; step < KNOB_STEPS / 2; ++step)
        TEST_ASSERT_TRUE(resonanceAtTone(knobAtStep(step + 1, KNOB_STEPS)) > resonanceAtTone(knobAtStep(step, KNOB_STEPS)));
    for (size_t step = KNOB_STEPS / 2; step < KNOB_STEPS; ++step)
        TEST_ASSERT_TRUE(resonanceAtTone(knobAtStep(step + 1, KNOB_STEPS)) < resonanceAtTone(knobAtStep(step, KNOB_STEPS)));
}

// ================= SEND and the pedal (criterion 1) =================

void testWithThePedalUnpluggedTheSendGainIsTheSendCurveOfTheKnobExactly() {
    for (float send : {KNOB_MIN, SOME_SEND, KNOB_MAX})
        assertExactly(fx::panel::sendCurveFor(send), parametersAtSend(send, fx::panel::PEDAL_UNPLUGGED).sendGain);
}

// The SEND curve (2026-12-19): the gain rises fast at the start of the knob and slowly at the end, with a soft knee in
// the middle. Exact at both ends.
void testTheSendCurveIsExactAtBothEndsOfTheKnob() {
    assertExactly(0.0f, fx::panel::sendCurveFor(KNOB_MIN));
    assertExactly(1.0f, fx::panel::sendCurveFor(KNOB_MAX));
}

void testTheSendCurveRisesStrictlyOverTheWholeKnob() {
    for (size_t step = 0; step < KNOB_STEPS; ++step)
        TEST_ASSERT_TRUE(fx::panel::sendCurveFor(knobAtStep(step + 1, KNOB_STEPS)) >
                         fx::panel::sendCurveFor(knobAtStep(step, KNOB_STEPS)));
}

float sendSlopeAt(size_t step) {
    const float below = fx::panel::sendCurveFor(knobAtStep(step, KNOB_STEPS));
    const float above = fx::panel::sendCurveFor(knobAtStep(step + 1, KNOB_STEPS));
    return (above - below) * static_cast<float>(KNOB_STEPS);
}

void testTheSendCurveIsSteepAtTheStartAndFlatAtTheEndByTheConfiguredRatio() {
    const float atStart = sendSlopeAt(0);
    const float atEnd = sendSlopeAt(KNOB_STEPS - 1);
    TEST_ASSERT_TRUE_MESSAGE(atStart > 1.0f, "the curve is not above the straight line at the start");
    TEST_ASSERT_TRUE_MESSAGE(atEnd < 1.0f, "the curve is not below the straight line at the end");
    TEST_ASSERT_FLOAT_WITHIN(0.05f * fx::delay::SEND_CURVE_SLOPE_RATIO, fx::delay::SEND_CURVE_SLOPE_RATIO,
                             atStart / atEnd);
}

void testTheSendCurveHasASoftKneeInTheMiddleNotACorner() {
    float largestChange = 0.0f;
    size_t whereAt = 0;
    for (size_t step = 0; step + 2 < KNOB_STEPS; ++step) {
        const float change = std::fabs(sendSlopeAt(step + 1) - sendSlopeAt(step));
        if (change > largestChange) {
            largestChange = change;
            whereAt = step;
        }
    }
    // A corner would change the slope by the whole difference of the two slopes (more than 1) in one step.
    TEST_ASSERT_TRUE_MESSAGE(largestChange < SEND_KNEE_MAX_SLOPE_CHANGE_PER_STEP, "the knee of the send curve is a corner");
    const float knob = static_cast<float>(whereAt) / static_cast<float>(KNOB_STEPS);
    TEST_ASSERT_TRUE_MESSAGE(knob > 0.4f && knob < 0.6f, "the knee of the send curve is not in the middle of the knob");
}

void testWithThePedalAtZeroTheSendGainIsPedalMinExactly() {
    for (float send : {KNOB_MIN, SOME_SEND, KNOB_MAX})
        assertExactly(PEDAL_MIN, parametersAtSend(send, KNOB_MIN).sendGain);
}

void testTheSendHelperIsExactAtBothEndsOfThePedal() {
    assertExactly(PEDAL_MINIMUM_FOR_THE_HELPER,
                  fx::panel::sendFor(SEND_FOR_THE_HELPER, KNOB_MIN, PEDAL_MINIMUM_FOR_THE_HELPER));
    assertExactly(SEND_FOR_THE_HELPER, fx::panel::sendFor(SEND_FOR_THE_HELPER, KNOB_MAX, PEDAL_MINIMUM_FOR_THE_HELPER));
}

void testTheSendHelperFollowsThePedalFormulaInBetween() {
    TEST_ASSERT_FLOAT_WITHIN(VALUE_TOLERANCE, SEND_ABOVE_THE_PEDAL_MINIMUM_MIDWAY,
                             fx::panel::sendFor(SEND_FOR_THE_HELPER, HALF, PEDAL_MINIMUM_FOR_THE_HELPER));
}

void testTheSendHelperLetsThePedalWorkInReverseWhenSendIsBelowThePedalMinimum() {
    assertExactly(PEDAL_MINIMUM_FOR_THE_HELPER,
                  fx::panel::sendFor(SEND_BELOW_THE_PEDAL_MINIMUM, KNOB_MIN, PEDAL_MINIMUM_FOR_THE_HELPER));
}

// ================= TIME (criterion 2) =================

void testTheDelayTimeIsExactAtBothEndsOfTheTimeKnob() {
    // The knob is a speed: its minimum is the longer delay.
    assertExactly(TIME_AT_KNOB_MAX_MS, parametersAtTime(KNOB_MIN).delayMs);
    assertExactly(TIME_AT_KNOB_MIN_MS, parametersAtTime(KNOB_MAX).delayMs);
}

void testTheDelayTimeAtHalfTheKnobIsTheGeometricMeanOfTheEnds() {
    assertWithinRelativeTolerance(geometricMeanOfTheTimeEnds(), parametersAtTime(HALF).delayMs);
}

void testTheDelayTimeFallsStrictlyOverTheWholeKnob() {
    for (size_t step = 0; step < KNOB_STEPS; ++step)
        TEST_ASSERT_TRUE(parametersAtTime(knobAtStep(step + 1, KNOB_STEPS)).delayMs <
                         parametersAtTime(knobAtStep(step, KNOB_STEPS)).delayMs);
}

void testTheSpeedDirectionIsExactAtBothEndsOfTheKnob() {
    assertExactly(TIME_AT_KNOB_MAX_MS,
                  fx::panel::onExponentialCurve(KNOB_MIN, TIME_AT_KNOB_MAX_MS, TIME_AT_KNOB_MIN_MS));
    assertExactly(TIME_AT_KNOB_MIN_MS,
                  fx::panel::onExponentialCurve(KNOB_MAX, TIME_AT_KNOB_MAX_MS, TIME_AT_KNOB_MIN_MS));
}

void testTheSpeedDirectionAtHalfTheKnobIsTheGeometricMeanOfTheEnds() {
    assertWithinRelativeTolerance(geometricMeanOfTheTimeEnds(),
                                  fx::panel::onExponentialCurve(HALF, TIME_AT_KNOB_MAX_MS, TIME_AT_KNOB_MIN_MS));
}

void testTheSpeedDirectionFallsStrictlyOverTheWholeKnob() {
    for (size_t step = 0; step < KNOB_STEPS; ++step)
        TEST_ASSERT_TRUE(
            fx::panel::onExponentialCurve(knobAtStep(step + 1, KNOB_STEPS), TIME_AT_KNOB_MAX_MS, TIME_AT_KNOB_MIN_MS) <
            fx::panel::onExponentialCurve(knobAtStep(step, KNOB_STEPS), TIME_AT_KNOB_MAX_MS, TIME_AT_KNOB_MIN_MS));
}

// ================= LEVEL (criterion 3) =================

void testTheDelayLevelIsZeroAtLevelZeroAndTheMaximumAtLevelOne() {
    assertExactly(0.0f, parametersAtLevel(KNOB_MIN).delayLevel);
    assertExactly(DELAY_LEVEL_MAX, parametersAtLevel(KNOB_MAX).delayLevel);
}

void testTheDelayLevelAtHalfTheKnobFollowsTheAudioTaper() {
    const float expected = DELAY_LEVEL_MAX * std::pow(HALF, LEVEL_CURVE_EXPONENT);
    TEST_ASSERT_FLOAT_WITHIN(VALUE_TOLERANCE, expected, parametersAtLevel(HALF).delayLevel);
}

void testTheDelayLevelNeverBoostsAndRisesStrictlyOverTheWholeKnob() {
    for (size_t step = 0; step <= KNOB_STEPS; ++step) {
        TEST_ASSERT_TRUE(parametersAtLevel(knobAtStep(step, KNOB_STEPS)).delayLevel <= DELAY_LEVEL_MAX);
        if (step == 0) continue;
        TEST_ASSERT_TRUE(parametersAtLevel(knobAtStep(step, KNOB_STEPS)).delayLevel >
                         parametersAtLevel(knobAtStep(step - 1, KNOB_STEPS)).delayLevel);
    }
}

// ================= FEEDBACK (criteria 4 to 6) =================

void testBelowTheSharedRangeSongAndChaosGiveTheSameFeedback() {
    for (size_t step = 0; knobAtStep(step, KNOB_STEPS) <= FEEDBACK_SHARED_KNOB_RANGE; ++step) {
        const float knob = knobAtStep(step, KNOB_STEPS);
        assertExactly(feedbackAt(knob, DelayMode::Song), feedbackAt(knob, DelayMode::Chaos));
    }
}

void testTheSharedRangeRunsFromZeroToTheSharedTop() {
    assertExactly(0.0f, feedbackAt(KNOB_MIN, DelayMode::Song));
    TEST_ASSERT_FLOAT_WITHIN(VALUE_TOLERANCE, FEEDBACK_AT_SHARED_TOP,
                             feedbackAt(FEEDBACK_SHARED_KNOB_RANGE, DelayMode::Song));
    TEST_ASSERT_FLOAT_WITHIN(VALUE_TOLERANCE, FEEDBACK_AT_SHARED_TOP,
                             feedbackAt(FEEDBACK_SHARED_KNOB_RANGE, DelayMode::Chaos));
}

void testAtTheKnobMaximumSongGivesItsLimitAndChaosGivesAboveOne() {
    assertExactly(SONG_FEEDBACK_MAX, feedbackAt(KNOB_MAX, DelayMode::Song));
    assertExactly(CHAOS_FEEDBACK_MAX, feedbackAt(KNOB_MAX, DelayMode::Chaos));
}

// The steepest slope of a mode, per unit of knob: the shared part or its own top part.
float steepestFeedbackSlope(float modeMax) {
    const float sharedSlope = FEEDBACK_AT_SHARED_TOP / FEEDBACK_SHARED_KNOB_RANGE;
    const float topSlope = (modeMax - FEEDBACK_AT_SHARED_TOP) / (1.0f - FEEDBACK_SHARED_KNOB_RANGE);
    return std::fmax(sharedSlope, topSlope);
}

void assertFeedbackRisesInSmallSteps(DelayMode mode, float modeMax) {
    const float largestStep = steepestFeedbackSlope(modeMax) / static_cast<float>(FEEDBACK_STEPS) * STEP_BOUND_ROUNDING;
    for (size_t step = 1; step <= FEEDBACK_STEPS; ++step) {
        const float rise = feedbackAt(knobAtStep(step, FEEDBACK_STEPS), mode) -
                           feedbackAt(knobAtStep(step - 1, FEEDBACK_STEPS), mode);
        TEST_ASSERT_TRUE_MESSAGE(rise > 0.0f, "a step of the knob does not raise the feedback");
        TEST_ASSERT_TRUE_MESSAGE(rise <= largestStep, "a step of the knob raises the feedback too much");
    }
}

void testInSongTheFeedbackIsContinuousAndRisesAtEveryStep() {
    assertFeedbackRisesInSmallSteps(DelayMode::Song, SONG_FEEDBACK_MAX);
}

void testInChaosTheFeedbackIsContinuousAndRisesAtEveryStep() {
    assertFeedbackRisesInSmallSteps(DelayMode::Chaos, CHAOS_FEEDBACK_MAX);
}

// ---- T16: a panel reading outside the knobs is kept inside them before the voicing.

constexpr float READING_BELOW_THE_KNOB = -1.0f;
constexpr float READING_ABOVE_THE_KNOB = 2.0f;
constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
constexpr float INFINITY_UP = std::numeric_limits<float>::infinity();
// A setting in range for the controls not under test, the same on both sides of a comparison.
constexpr float OTHER_KNOB = 0.4f;
constexpr float OTHER_PEDAL = 0.7f;
constexpr float BELOW_THE_KNOB_READINGS[] = {READING_BELOW_THE_KNOB, -INFINITY_UP, NOT_A_NUMBER};
constexpr float ABOVE_THE_KNOB_READINGS[] = {READING_ABOVE_THE_KNOB, INFINITY_UP};

struct Control {
    const char* name;
    void (*set)(PanelState&, float);
};

const Control CONTROLS[] = {
    {"SEND", [](PanelState& panel, float value) { panel.send = value; }},
    {"TIME", [](PanelState& panel, float value) { panel.time = value; }},
    {"FEEDBACK", [](PanelState& panel, float value) { panel.feedback = value; }},
    {"LEVEL", [](PanelState& panel, float value) { panel.level = value; }},
    {"TONE", [](PanelState& panel, float value) { panel.tone = value; }},
    {"SPACE", [](PanelState& panel, float value) { panel.space = value; }},
    {"PEDAL", [](PanelState& panel, float value) { panel.pedal = value; }},
};

PanelState panelWithOneControlAt(const Control& control, float reading, DelayMode mode = DelayMode::Song) {
    PanelState panel{OTHER_KNOB, OTHER_KNOB, OTHER_KNOB, OTHER_KNOB, OTHER_KNOB, OTHER_KNOB, OTHER_PEDAL, mode};
    control.set(panel, reading);
    return panel;
}

void assertSameParameters(const fx::effects::FxParameters& expected, const fx::effects::FxParameters& actual,
                          const char* control, float reading) {
    const bool same = expected.sendGain == actual.sendGain && expected.delayMs == actual.delayMs &&
                      expected.feedback == actual.feedback && expected.delayLevel == actual.delayLevel &&
                      expected.toneHz == actual.toneHz && expected.toneAmount == actual.toneAmount &&
                      expected.toneResonance == actual.toneResonance &&
                      expected.reverbLevel == actual.reverbLevel &&
                      expected.reverbDecaySeconds == actual.reverbDecaySeconds;
    if (!same) fx::test::failWith("%s read as %g does not give the parameters of its end of the knob", control,
                                  static_cast<double>(reading));
}

void assertReadingsGiveTheEndOfTheKnob(const float* readings, size_t count, float end) {
    for (const Control& control : CONTROLS) {
        const auto atTheEnd = fx::panel::parametersFor(panelWithOneControlAt(control, end));
        for (size_t i = 0; i < count; ++i) {
            assertSameParameters(atTheEnd, fx::panel::parametersFor(panelWithOneControlAt(control, readings[i])),
                                 control.name, readings[i]);
        }
    }
}

void testAReadingBelowTheKnobOrNanGivesTheControlAtZero() {
    assertReadingsGiveTheEndOfTheKnob(BELOW_THE_KNOB_READINGS, std::size(BELOW_THE_KNOB_READINGS), KNOB_MIN);
}

void testAReadingAboveTheKnobGivesTheControlAtOne() {
    assertReadingsGiveTheEndOfTheKnob(ABOVE_THE_KNOB_READINGS, std::size(ABOVE_THE_KNOB_READINGS), KNOB_MAX);
}

void assertDelayBetweenTheTimeEnds(float reading) {
    const float delayMs = parametersAtTime(reading).delayMs;
    const float shortest = std::min(TIME_AT_KNOB_MIN_MS, TIME_AT_KNOB_MAX_MS);
    const float longest = std::max(TIME_AT_KNOB_MIN_MS, TIME_AT_KNOB_MAX_MS);
    if (!(delayMs >= shortest && delayMs <= longest))
        fx::test::failWith("TIME %g gives %g ms, outside %g..%g", static_cast<double>(reading),
                           static_cast<double>(delayMs), static_cast<double>(shortest), static_cast<double>(longest));
}

void testABrokenTimeAlwaysGivesADelayBetweenTheTimeEnds() {
    for (float reading : {NOT_A_NUMBER, INFINITY_UP, -INFINITY_UP, READING_BELOW_THE_KNOB, READING_ABOVE_THE_KNOB})
        assertDelayBetweenTheTimeEnds(reading);
}

void testAModeThatIsNeitherSongNorChaosIsSong() {
    PanelState panel;
    panel.feedback = KNOB_MAX;
    panel.mode = static_cast<DelayMode>(2);
    assertExactly(SONG_FEEDBACK_MAX, fx::panel::parametersFor(panel).feedback);
}
}  // namespace

void runPanelVoicingTests() {
    RUN_TEST(testWithThePedalUnpluggedTheSendGainIsTheSendCurveOfTheKnobExactly);
    RUN_TEST(testTheToneResonanceIsExactlyZeroAtBothEndsOfTheKnob);
    RUN_TEST(testTheToneResonanceIsFullInTheMiddleOfTheKnob);
    RUN_TEST(testTheToneResonanceRisesToTheMiddleAndFallsAfterIt);
    RUN_TEST(testTheSendCurveIsExactAtBothEndsOfTheKnob);
    RUN_TEST(testTheSendCurveRisesStrictlyOverTheWholeKnob);
    RUN_TEST(testTheSendCurveIsSteepAtTheStartAndFlatAtTheEndByTheConfiguredRatio);
    RUN_TEST(testTheSendCurveHasASoftKneeInTheMiddleNotACorner);
    RUN_TEST(testWithThePedalAtZeroTheSendGainIsPedalMinExactly);
    RUN_TEST(testTheSendHelperIsExactAtBothEndsOfThePedal);
    RUN_TEST(testTheSendHelperFollowsThePedalFormulaInBetween);
    RUN_TEST(testTheSendHelperLetsThePedalWorkInReverseWhenSendIsBelowThePedalMinimum);
    RUN_TEST(testTheDelayTimeIsExactAtBothEndsOfTheTimeKnob);
    RUN_TEST(testTheDelayTimeAtHalfTheKnobIsTheGeometricMeanOfTheEnds);
    RUN_TEST(testTheDelayTimeFallsStrictlyOverTheWholeKnob);
    RUN_TEST(testTheSpeedDirectionIsExactAtBothEndsOfTheKnob);
    RUN_TEST(testTheSpeedDirectionAtHalfTheKnobIsTheGeometricMeanOfTheEnds);
    RUN_TEST(testTheSpeedDirectionFallsStrictlyOverTheWholeKnob);
    RUN_TEST(testTheExponentialCurveIsExactAtBothEndsWhicheverEndIsLarger);
    RUN_TEST(testTheExponentialCurveHasAnEqualRatioPerTurn);
    RUN_TEST(testTheExponentialCurveRisesOrFallsMonotonically);
    RUN_TEST(testTheDelayLevelIsZeroAtLevelZeroAndTheMaximumAtLevelOne);
    RUN_TEST(testTheDelayLevelAtHalfTheKnobFollowsTheAudioTaper);
    RUN_TEST(testTheDelayLevelNeverBoostsAndRisesStrictlyOverTheWholeKnob);
    RUN_TEST(testBelowTheSharedRangeSongAndChaosGiveTheSameFeedback);
    RUN_TEST(testTheSharedRangeRunsFromZeroToTheSharedTop);
    RUN_TEST(testAtTheKnobMaximumSongGivesItsLimitAndChaosGivesAboveOne);
    RUN_TEST(testInSongTheFeedbackIsContinuousAndRisesAtEveryStep);
    RUN_TEST(testInChaosTheFeedbackIsContinuousAndRisesAtEveryStep);
    RUN_TEST(testTheToneIsExactlyFlatAtToneZeroAndTheHighpassAloneAtToneOne);
    RUN_TEST(testTheToneCornerRisesWithTheToneKnob);
    RUN_TEST(testTheReverbLevelIsZeroAtSpaceZeroAndFullAtSpaceOne);
    RUN_TEST(testTheReverbLevelAtHalfTheKnobFollowsTheAudioTaper);
    RUN_TEST(testTheReverbLevelRisesStrictlyOverTheWholeKnob);
    RUN_TEST(testASpaceOutsideTheKnobOrNanGivesAReverbLevelBetweenNoneAndFull);
    RUN_TEST(testTheReverbDecayIsTheLongestAtEverySpace);
    RUN_TEST(testAReadingBelowTheKnobOrNanGivesTheControlAtZero);
    RUN_TEST(testAReadingAboveTheKnobGivesTheControlAtOne);
    RUN_TEST(testABrokenTimeAlwaysGivesADelayBetweenTheTimeEnds);
    RUN_TEST(testAModeThatIsNeitherSongNorChaosIsSong);
}
