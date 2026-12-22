#include <unity.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <random>

#include "controls/panel_reader.h"
#include "fx_config.h"
#include "knob_codes.h"

using fx::controls::ADC_CHANNELS;
using fx::controls::KNOB_CHANNELS;
using fx::controls::MODE_CHANNEL;
using fx::controls::PanelReader;
using fx::controls::PEDAL_CHANNEL;
using fx::panel::DelayMode;
using fx::panel::PanelState;
using knob_model::SCANS_IN_SMOOTHING_TIME;
using knob_model::SCANS_PER_SECOND;
using knob_model::settledPosition;

namespace {
using Codes = std::array<uint8_t, ADC_CHANNELS>;
constexpr float POSITION_TOLERANCE = 1e-6f;  // float rounding of the mapping
constexpr uint8_t SWITCH_LOW_CODE = 0;
constexpr uint8_t SWITCH_HIGH_CODE = 255;
constexpr int RANDOM_SCANS = 10000;
// Measured on the box 2026-12-22 (docs/analog/README.md), independent of the configured ends.
constexpr int MEASURED_HEEL_CODE = 75;
constexpr int MEASURED_TOE_CODE = 196;
constexpr int EMPTY_JACK_CODE = 255;

Codes withPedalCode(int code) {
    Codes codes{};
    codes[PEDAL_CHANNEL] = static_cast<uint8_t>(code);
    return codes;
}

// A fresh reader takes the first code at once.
float pedalAfterHolding(int code) { return PanelReader().next(withPedalCode(code)).pedal; }

float settledPedal(int code) {
    const int low = fx::controls::PEDAL_HEEL_CODE + fx::controls::KNOB_HYSTERESIS_LSB;
    const int high = fx::controls::PEDAL_TOE_CODE - fx::controls::KNOB_HYSTERESIS_LSB;
    float position = static_cast<float>(code - low) / static_cast<float>(high - low);
    return std::min(1.0f, std::max(0.0f, position));
}

std::array<float, 6> knobsOf(const PanelState& state) {
    return {state.send, state.time, state.feedback, state.level, state.tone, state.space};
}

void assertWellFormed(const PanelState& state) {
    for (float knob : knobsOf(state)) {
        TEST_ASSERT_TRUE(std::isfinite(knob));
        TEST_ASSERT_TRUE(knob >= 0.0f && knob <= 1.0f);
    }
    TEST_ASSERT_TRUE(std::isfinite(state.pedal));
    TEST_ASSERT_TRUE(state.pedal >= 0.0f && state.pedal <= 1.0f);
    TEST_ASSERT_TRUE(state.mode == DelayMode::Song || state.mode == DelayMode::Chaos);
}
}  // namespace

void testPanelReaderTakesEachKnobFromItsOwnChannel() {
    Codes codes{};
    for (size_t channel = 0; channel < ADC_CHANNELS; ++channel) {
        codes[channel] = static_cast<uint8_t>(20 + 30 * channel);
    }
    codes[MODE_CHANNEL] = SWITCH_HIGH_CODE;
    PanelState state = PanelReader().next(codes);
    std::array<float, 6> knobs = knobsOf(state);
    for (size_t knob = 0; knob < knobs.size(); ++knob) {
        TEST_ASSERT_FLOAT_WITHIN(POSITION_TOLERANCE, settledPosition(codes[KNOB_CHANNELS[knob]]), knobs[knob]);
    }
}

void testPanelReaderTakesTheModeFromTheSwitchChannel() {
    Codes codes{};
    codes[MODE_CHANNEL] = SWITCH_HIGH_CODE;
    DelayMode high = PanelReader().next(codes).mode;
    codes[MODE_CHANNEL] = SWITCH_LOW_CODE;
    DelayMode low = PanelReader().next(codes).mode;
    DelayMode chaos = DelayMode::Chaos;
    DelayMode song = DelayMode::Song;
    TEST_ASSERT_TRUE(high == (fx::controls::MODE_CHAOS_AT_HIGH_CODE ? chaos : song));
    TEST_ASSERT_TRUE(low == (fx::controls::MODE_CHAOS_AT_HIGH_CODE ? song : chaos));
}

void testThePedalReadsZeroAtTheHeelAndOneAtTheToe() {
    for (int noise = -1; noise <= 1; ++noise) {
        TEST_ASSERT_EQUAL_FLOAT(0.0f, pedalAfterHolding(MEASURED_HEEL_CODE + noise));
        TEST_ASSERT_EQUAL_FLOAT(1.0f, pedalAfterHolding(MEASURED_TOE_CODE + noise));
    }
}

void testAnEmptyPedalJackReadsAsUnplugged() {
    TEST_ASSERT_EQUAL_FLOAT(fx::panel::PEDAL_UNPLUGGED, pedalAfterHolding(EMPTY_JACK_CODE));
}

void testThePedalIsStraightBetweenItsEnds() {
    float before = 0.0f;
    for (int code = 0; code < 256; ++code) {
        float pedal = pedalAfterHolding(code);
        TEST_ASSERT_FLOAT_WITHIN(POSITION_TOLERANCE, settledPedal(code), pedal);
        TEST_ASSERT_TRUE(pedal >= before);
        before = pedal;
    }
}

void testARestingPedalDoesNotMoveWithOneCodeOfNoise() {
    for (int rest : {MEASURED_HEEL_CODE, 100, 135, 170, MEASURED_TOE_CODE}) {
        PanelReader reader;
        std::mt19937 engine(static_cast<uint32_t>(rest));
        float settled = 0.0f;
        for (size_t scan = 0; scan < 10 * SCANS_PER_SECOND; ++scan) {
            int noisy = rest + static_cast<int>(engine() % 3) - 1;
            float pedal = reader.next(withPedalCode(noisy)).pedal;
            if (scan == SCANS_PER_SECOND) settled = pedal;
            if (scan > SCANS_PER_SECOND) TEST_ASSERT_TRUE(settled == pedal);
        }
    }
}

void testAFastPedalSweepArrivesWithinTheSmoothingTime() {
    PanelReader reader;
    reader.next(withPedalCode(MEASURED_HEEL_CODE));
    float pedal = 0.0f;
    for (size_t scan = 0; scan < SCANS_IN_SMOOTHING_TIME; ++scan) {
        pedal = reader.next(withPedalCode(MEASURED_TOE_CODE)).pedal;
    }
    TEST_ASSERT_FLOAT_WITHIN(0.0101f, 1.0f, pedal);  // "within 1 %", the meaning of every smoothing time
}

void testPanelReaderIsWellFormedForEveryCodeOnEveryChannel() {
    PanelReader reader;
    for (int code = 0; code < 256; ++code) {
        Codes all;
        all.fill(static_cast<uint8_t>(code));
        assertWellFormed(reader.next(all));
        for (size_t channel = 0; channel < ADC_CHANNELS; ++channel) {
            Codes one{};
            one[channel] = static_cast<uint8_t>(code);
            assertWellFormed(reader.next(one));
        }
    }
}

void testPanelReaderIsWellFormedForRandomScans() {
    PanelReader reader;
    std::mt19937 engine(11);
    for (int scan = 0; scan < RANDOM_SCANS; ++scan) {
        Codes codes;
        for (uint8_t& code : codes) code = static_cast<uint8_t>(engine() % 256);
        assertWellFormed(reader.next(codes));
    }
}

void testChannelConfigurationIsDistinctAndOnTheConverter() {
    std::array<bool, ADC_CHANNELS> used{};
    auto claim = [&](size_t channel) {
        TEST_ASSERT_TRUE(channel < ADC_CHANNELS);
        TEST_ASSERT_FALSE(used[channel]);
        used[channel] = true;
    };
    for (size_t channel : KNOB_CHANNELS) claim(channel);
    claim(PEDAL_CHANNEL);
    claim(MODE_CHANNEL);
}

void runPanelReaderTests() {
    RUN_TEST(testPanelReaderTakesEachKnobFromItsOwnChannel);
    RUN_TEST(testPanelReaderTakesTheModeFromTheSwitchChannel);
    RUN_TEST(testThePedalReadsZeroAtTheHeelAndOneAtTheToe);
    RUN_TEST(testAnEmptyPedalJackReadsAsUnplugged);
    RUN_TEST(testThePedalIsStraightBetweenItsEnds);
    RUN_TEST(testARestingPedalDoesNotMoveWithOneCodeOfNoise);
    RUN_TEST(testAFastPedalSweepArrivesWithinTheSmoothingTime);
    RUN_TEST(testPanelReaderIsWellFormedForEveryCodeOnEveryChannel);
    RUN_TEST(testPanelReaderIsWellFormedForRandomScans);
    RUN_TEST(testChannelConfigurationIsDistinctAndOnTheConverter);
}
