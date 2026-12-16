#include <unity.h>

#include "controls/panel_reader.h"
#include "controls/switch_decoder.h"
#include "fx_config.h"

using fx::controls::SwitchDecoder;
using fx::controls::SwitchPosition;
using fx::controls::SWITCH_HIGH_ABOVE_CODE;
using fx::controls::SWITCH_LOW_BELOW_CODE;
using fx::panel::DelayMode;

namespace {
constexpr int FLICKER_LSB = 3;
constexpr int MIDDLE_CODE = 128;

uint8_t code(int value) { return static_cast<uint8_t>(value); }

SwitchDecoder decoderSetTo(SwitchPosition position) {
    SwitchDecoder decoder;
    decoder.next(position == SwitchPosition::High ? 255 : 0);
    return decoder;
}
}  // namespace

void testSwitchFirstCodeDecidesAtOnce() {
    for (int value : {0, 1, MIDDLE_CODE}) {
        SwitchDecoder decoder;
        TEST_ASSERT_TRUE(decoder.next(code(value)) == SwitchPosition::Low);
    }
    for (int value : {MIDDLE_CODE + 1, 200, 255}) {
        SwitchDecoder decoder;
        TEST_ASSERT_TRUE(decoder.next(code(value)) == SwitchPosition::High);
    }
}

void testSwitchFollowsTheSwitch() {
    SwitchDecoder decoder = decoderSetTo(SwitchPosition::Low);
    TEST_ASSERT_TRUE(decoder.next(code(SWITCH_HIGH_ABOVE_CODE + 1)) == SwitchPosition::High);
    TEST_ASSERT_TRUE(decoder.next(code(SWITCH_LOW_BELOW_CODE - 1)) == SwitchPosition::Low);
    TEST_ASSERT_TRUE(decoder.next(255) == SwitchPosition::High);
    TEST_ASSERT_TRUE(decoder.next(0) == SwitchPosition::Low);
}

void testPolarityDecidesWhichPositionIsChaos() {
    using fx::controls::delayModeOf;
    TEST_ASSERT_TRUE(delayModeOf(SwitchPosition::High, true) == DelayMode::Chaos);
    TEST_ASSERT_TRUE(delayModeOf(SwitchPosition::Low, true) == DelayMode::Song);
    TEST_ASSERT_TRUE(delayModeOf(SwitchPosition::High, false) == DelayMode::Song);
    TEST_ASSERT_TRUE(delayModeOf(SwitchPosition::Low, false) == DelayMode::Chaos);
}

void testSwitchDoesNotChatterAroundEitherThreshold() {
    SwitchDecoder high = decoderSetTo(SwitchPosition::High);
    for (int offset = -FLICKER_LSB; offset <= FLICKER_LSB; ++offset) {
        TEST_ASSERT_TRUE(high.next(code(SWITCH_HIGH_ABOVE_CODE + offset)) == SwitchPosition::High);
    }
    SwitchDecoder low = decoderSetTo(SwitchPosition::Low);
    for (int offset = -FLICKER_LSB; offset <= FLICKER_LSB; ++offset) {
        TEST_ASSERT_TRUE(low.next(code(SWITCH_LOW_BELOW_CODE + offset)) == SwitchPosition::Low);
    }
}

void testSwitchKeepsItsPositionInTheBandBetweenTheThresholds() {
    for (SwitchPosition position : {SwitchPosition::Low, SwitchPosition::High}) {
        SwitchDecoder decoder = decoderSetTo(position);
        for (int value = SWITCH_LOW_BELOW_CODE; value <= SWITCH_HIGH_ABOVE_CODE; ++value) {
            TEST_ASSERT_TRUE(decoder.next(code(value)) == position);
        }
    }
}

void testSwitchCleanMoveAcrossTheBandChangesOnce() {
    SwitchDecoder up = decoderSetTo(SwitchPosition::Low);
    int changes = 0;
    SwitchPosition previous = SwitchPosition::Low;
    for (int value = 0; value <= 255; ++value) {
        SwitchPosition position = up.next(code(value));
        if (position != previous) ++changes;
        previous = position;
    }
    TEST_ASSERT_EQUAL_INT(1, changes);
    SwitchDecoder down = decoderSetTo(SwitchPosition::High);
    changes = 0;
    previous = SwitchPosition::High;
    for (int value = 255; value >= 0; --value) {
        SwitchPosition position = down.next(code(value));
        if (position != previous) ++changes;
        previous = position;
    }
    TEST_ASSERT_EQUAL_INT(1, changes);
}

void runSwitchDecoderTests() {
    RUN_TEST(testSwitchFirstCodeDecidesAtOnce);
    RUN_TEST(testSwitchFollowsTheSwitch);
    RUN_TEST(testPolarityDecidesWhichPositionIsChaos);
    RUN_TEST(testSwitchDoesNotChatterAroundEitherThreshold);
    RUN_TEST(testSwitchKeepsItsPositionInTheBandBetweenTheThresholds);
    RUN_TEST(testSwitchCleanMoveAcrossTheBandChangesOnce);
}
