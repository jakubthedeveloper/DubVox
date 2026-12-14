#include <unity.h>

#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>

#include "dsp/flush_to_zero.h"
#include "fx_config.h"

using fx::audio::EXACT_ZERO_BELOW;
using fx::dsp::flushToZero;

namespace {
// The largest denormal: the float just below the smallest normal one.
const float LARGEST_DENORMAL = std::nextafter(FLT_MIN, 0.0f);
constexpr float MICRO = 1e-6f;
constexpr float HALF = 0.5f;
constexpr float FULL_SCALE = 1.0f;
constexpr float HUGE_VALUE = 1e30f;

uint32_t bitsOf(float x) {
    uint32_t bits;
    std::memcpy(&bits, &x, sizeof bits);
    return bits;
}

void testValuesBelowTheFloorBecomeExactlyZero() {
    const float belowTheFloor[] = {0.0f,
                                   -0.0f,
                                   EXACT_ZERO_BELOW / 2.0f,
                                   -EXACT_ZERO_BELOW / 2.0f,
                                   std::numeric_limits<float>::denorm_min(),
                                   -std::numeric_limits<float>::denorm_min(),
                                   LARGEST_DENORMAL,
                                   -LARGEST_DENORMAL};
    for (float x : belowTheFloor) TEST_ASSERT_TRUE_MESSAGE(flushToZero(x) == 0.0f, "not exactly 0");
}

void testValuesFromTheFloorUpPassBitForBit() {
    const float infinity = std::numeric_limits<float>::infinity();
    const float fromTheFloorUp[] = {EXACT_ZERO_BELOW, -EXACT_ZERO_BELOW, MICRO,      -MICRO,     HALF,     -HALF,
                                    FULL_SCALE,       -FULL_SCALE,       HUGE_VALUE, -HUGE_VALUE, infinity, -infinity};
    for (float x : fromTheFloorUp) TEST_ASSERT_EQUAL_HEX32(bitsOf(x), bitsOf(flushToZero(x)));
}

void testNanStaysNan() {
    TEST_ASSERT_TRUE(std::isnan(flushToZero(std::numeric_limits<float>::quiet_NaN())));
}

static_assert(flushToZero(EXACT_ZERO_BELOW / 2.0f) == 0.0f, "flushToZero must work at compile time");
}  // namespace

void runFlushToZeroTests() {
    RUN_TEST(testValuesBelowTheFloorBecomeExactlyZero);
    RUN_TEST(testValuesFromTheFloorUpPassBitForBit);
    RUN_TEST(testNanStaysNan);
}
