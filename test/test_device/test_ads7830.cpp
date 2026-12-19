#include <unity.h>

#include <array>

#include "device/ads7830.h"

using namespace fx::device;

namespace {
void testCommandBytesFollowTheDatasheetsChannelSelectOrder() {
    const std::array<uint8_t, 8> expected = {0x84, 0xC4, 0x94, 0xD4, 0xA4, 0xE4, 0xB4, 0xF4};
    for (size_t channel = 0; channel < expected.size(); ++channel) {
        TEST_ASSERT_EQUAL_HEX8(expected[channel], ads7830CommandFor(channel));
    }
}
}  // namespace

void runAds7830Tests() { RUN_TEST(testCommandBytesFollowTheDatasheetsChannelSelectOrder); }
