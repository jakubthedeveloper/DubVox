#include <unity.h>

#include <array>

#include "device/codec_settings.h"

using namespace fx::device;

namespace {
// The table of the codec check, in write order, for 16-bit data.
constexpr std::array<CodecRegister, CODEC_SETTINGS_COUNT> EXPECTED_SIXTEEN_BIT = {{
    {0x19, 0x04}, {0x01, 0x50}, {0x02, 0x00}, {0x08, 0x00}, {0x04, 0xC0}, {0x00, 0x12}, {0x03, 0xFF},
    {0x09, 0x00}, {0x0A, 0x50}, {0x0B, 0x02}, {0x0C, 0x0C}, {0x0D, 0x02}, {0x0E, 0x30}, {0x0F, 0x00},
    {0x10, 0x00}, {0x11, 0x00}, {0x12, 0x00}, {0x16, 0x00}, {0x17, 0x18}, {0x18, 0x02}, {0x1A, 0x00},
    {0x26, 0x00}, {0x27, 0x90}, {0x2A, 0x00}, {0x2B, 0x80}, {0x2E, 0x1E}, {0x30, 0x1E}, {0x03, 0xA9},
    {0x04, 0x68}, {0x19, 0x22},
}};
constexpr uint8_t ADC_WORD_LENGTH_REGISTER = 0x0C;
constexpr uint8_t DAC_WORD_LENGTH_REGISTER = 0x17;
constexpr uint8_t DAC_MUTE_REGISTER = 0x19;
constexpr uint8_t TWENTY_FOUR_BIT_ADC_VALUE = 0x00;
constexpr uint8_t TWENTY_FOUR_BIT_DAC_VALUE = 0x00;

void testSixteenBitSettingsAreTheCodecCheckTableInOrder() {
    const auto& settings = codecSettings(SampleBits::Sixteen);
    for (size_t i = 0; i < settings.size(); ++i) {
        TEST_ASSERT_EQUAL_HEX8(EXPECTED_SIXTEEN_BIT[i].address, settings[i].address);
        TEST_ASSERT_EQUAL_HEX8(EXPECTED_SIXTEEN_BIT[i].value, settings[i].value);
    }
}

void testTwentyFourBitDiffersOnlyInTheTwoWordLengthRegisters() {
    const auto& sixteen = codecSettings(SampleBits::Sixteen);
    const auto& twentyFour = codecSettings(SampleBits::TwentyFour);
    for (size_t i = 0; i < sixteen.size(); ++i) {
        TEST_ASSERT_EQUAL_HEX8(sixteen[i].address, twentyFour[i].address);
        if (sixteen[i].address == ADC_WORD_LENGTH_REGISTER) {
            TEST_ASSERT_EQUAL_HEX8(TWENTY_FOUR_BIT_ADC_VALUE, twentyFour[i].value);
        } else if (sixteen[i].address == DAC_WORD_LENGTH_REGISTER) {
            TEST_ASSERT_EQUAL_HEX8(TWENTY_FOUR_BIT_DAC_VALUE, twentyFour[i].value);
        } else {
            TEST_ASSERT_EQUAL_HEX8(sixteen[i].value, twentyFour[i].value);
        }
    }
}

void testTheDacIsMutedFirstAndUnmutedLastInBothWidths() {
    for (SampleBits bits : {SampleBits::Sixteen, SampleBits::TwentyFour}) {
        const auto& settings = codecSettings(bits);
        TEST_ASSERT_EQUAL_HEX8(DAC_MUTE_REGISTER, settings.front().address);
        TEST_ASSERT_EQUAL_HEX8(0x04, settings.front().value);
        TEST_ASSERT_EQUAL_HEX8(DAC_MUTE_REGISTER, settings.back().address);
        TEST_ASSERT_EQUAL_HEX8(0x22, settings.back().value);
    }
}
}  // namespace

void runCodecSettingsTests() {
    RUN_TEST(testSixteenBitSettingsAreTheCodecCheckTableInOrder);
    RUN_TEST(testTwentyFourBitDiffersOnlyInTheTwoWordLengthRegisters);
    RUN_TEST(testTheDacIsMutedFirstAndUnmutedLastInBothWidths);
}
