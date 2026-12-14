#include <unity.h>

#include <cstddef>
#include <cstdint>
#include <initializer_list>

#include "analyzers.h"
#include "audio_signal.h"
#include "effects/focus_filter.h"
#include "fx_config.h"
#include "generators.h"

using fx::effects::FocusFilter;
using fx::filter::FILTER_AT_KNOB_MAX_HZ;
using fx::filter::FILTER_AT_KNOB_MIN_HZ;
using fx::test::Signal;

namespace {
constexpr float FULL_SCALE = 1.0f;
constexpr float NOISE_SECONDS = 0.5f;
constexpr uint32_t NOISE_SEED = 37;
constexpr float SINE_SECONDS = 1.0f;
constexpr float MIDDLE_HZ = 1000.0f;
constexpr float FAR_BELOW_THE_CORNER_HZ = 50.0f;
constexpr float FAR_ABOVE_THE_CORNER_HZ = 8000.0f;
constexpr float CORNER_GAIN_DB = -3.0103f;
// A one-pole at 1 kHz is -0.01 dB at 50 Hz; the rest is the window of the measurement and float rounding.
constexpr float PASSBAND_TOLERANCE_DB = 0.05f;
constexpr float CORNER_TOLERANCE_DB = 0.05f;
// A one-pole falls about 19 dB from 1 kHz to 8 kHz (prewarped); anything gentler is not a low-pass at the corner.
constexpr float FAR_ABOVE_THE_CORNER_MAX_DB = -15.0f;
// The measurement of a flat response, not a boost: window and float rounding.
constexpr float NO_BOOST_TOLERANCE_DB = 0.01f;
constexpr float HALF_FOCUS = 0.5f;
constexpr float LOW_HZ = 100.0f;
constexpr float HIGH_HZ = 10000.0f;

Signal throughFilter(float filterHz, float focus, const Signal& input) {
    FocusFilter filter;
    filter.set(filterHz, focus);
    Signal output;
    output.reserve(input.size());
    for (float sample : input) output.push_back(filter.process(sample));
    return output;
}

float gainDb(float filterHz, float focus, float frequencyHz) {
    const Signal input = fx::test::sine(fx::test::framesFor(SINE_SECONDS), frequencyHz, FULL_SCALE);
    return fx::test::gainDbAt(input, throughFilter(filterHz, focus, input), frequencyHz);
}

void testAtFocusZeroTheFilterReturnsItsInputExactly() {
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    for (float filterHz : {FILTER_AT_KNOB_MIN_HZ, MIDDLE_HZ, FILTER_AT_KNOB_MAX_HZ}) {
        const Signal output = throughFilter(filterHz, 0.0f, noise);
        size_t differences = 0;
        for (size_t n = 0; n < noise.size(); ++n) {
            if (output[n] != noise[n]) ++differences;
        }
        TEST_ASSERT_EQUAL_size_t(0, differences);
    }
}

void testAtFocusOneTheFilterIsALowpassAtTheFilterFrequency() {
    TEST_ASSERT_FLOAT_WITHIN(PASSBAND_TOLERANCE_DB, 0.0f, gainDb(MIDDLE_HZ, 1.0f, FAR_BELOW_THE_CORNER_HZ));
    TEST_ASSERT_FLOAT_WITHIN(CORNER_TOLERANCE_DB, CORNER_GAIN_DB, gainDb(MIDDLE_HZ, 1.0f, MIDDLE_HZ));
    TEST_ASSERT_TRUE(gainDb(MIDDLE_HZ, 1.0f, FAR_ABOVE_THE_CORNER_HZ) < FAR_ABOVE_THE_CORNER_MAX_DB);
}

void testTheFilterNeverBoosts() {
    for (float focus : {0.0f, HALF_FOCUS, 1.0f}) {
        for (float filterHz : {FILTER_AT_KNOB_MIN_HZ, MIDDLE_HZ, FILTER_AT_KNOB_MAX_HZ}) {
            for (float frequencyHz : {LOW_HZ, MIDDLE_HZ, HIGH_HZ}) {
                TEST_ASSERT_TRUE(gainDb(filterHz, focus, frequencyHz) <= NO_BOOST_TOLERANCE_DB);
            }
        }
    }
}
}  // namespace

void runFocusFilterTests() {
    RUN_TEST(testAtFocusZeroTheFilterReturnsItsInputExactly);
    RUN_TEST(testAtFocusOneTheFilterIsALowpassAtTheFilterFrequency);
    RUN_TEST(testTheFilterNeverBoosts);
}
