#include <unity.h>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>

#include "analyzers.h"
#include "audio_signal.h"
#include "effects/tone_filter.h"
#include "fx_config.h"
#include "generators.h"
#include "tail_bounds.h"

using fx::effects::ToneFilter;
using fx::test::Signal;
using fx::tone::TONE_AT_KNOB_MAX_HZ;
using fx::tone::TONE_AT_KNOB_MIN_HZ;

namespace {
constexpr float FULL_SCALE = 1.0f;
constexpr float NOISE_SECONDS = 0.5f;
constexpr uint32_t NOISE_SEED = 37;
constexpr float SINE_SECONDS = 1.0f;
constexpr float MIDDLE_CORNER_HZ = 500.0f;
constexpr float HIGH_PASS_CORNER_HZ = 1000.0f;
constexpr float CORNER_GAIN_DB = -3.0103f;
// A first-order high-pass is 20 dB down a decade below its corner (prewarped: a little more); anything gentler is not
// a high-pass at the corner.
constexpr float DECADE_BELOW_MAX_DB = -15.0f;
// A first-order high-pass is -0.04 dB a decade above its corner; the rest is the window of the measurement.
constexpr float DECADE_ABOVE_TOLERANCE_DB = 0.5f;
constexpr float CORNER_TOLERANCE_DB = 0.05f;
// The measurement of a flat response, not a boost: window and float rounding.
constexpr float NO_BOOST_TOLERANCE_DB = 0.01f;
constexpr float DECADE = 10.0f;
// From below the lowest corner to near Nyquist: a boost would show at the corner, in the lows or in the highs.
constexpr float LOWEST_PROBE_HZ = 30.0f;
constexpr float LOW_PROBE_HZ = 100.0f;
constexpr float MIDDLE_PROBE_HZ = 1000.0f;
constexpr float HIGH_PROBE_HZ = 5000.0f;
constexpr float HIGHEST_PROBE_HZ = 15000.0f;
constexpr float FLAT = 0.0f;
constexpr float FULL_AMOUNT = 1.0f;
constexpr float LOW_TONE_AMOUNT = 0.25f;
constexpr float HALF_AMOUNT = 0.5f;
constexpr float TAIL_AMOUNT = 0.7f;
constexpr float STAYS_SILENT_SECONDS = 0.5f;
// At the lowest corner (40 Hz) a second is 40 time constants of the corner: DC is gone far below this.
constexpr float DC_LEFT_AFTER_A_SECOND = 1e-3f;

Signal throughTone(float toneHz, float amount, const Signal& input) {
    ToneFilter tone;
    tone.set(toneHz, amount);
    Signal output;
    output.reserve(input.size());
    for (float sample : input) output.push_back(tone.process(sample));
    return output;
}

float gainDb(float toneHz, float amount, float frequencyHz) {
    const Signal input = fx::test::sine(fx::test::framesFor(SINE_SECONDS), frequencyHz, FULL_SCALE);
    return fx::test::gainDbAt(input, throughTone(toneHz, amount, input), frequencyHz);
}

void testAtAmountZeroTheToneReturnsItsInputExactly() {
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    for (float toneHz : {TONE_AT_KNOB_MIN_HZ, MIDDLE_CORNER_HZ, TONE_AT_KNOB_MAX_HZ}) {
        const Signal output = throughTone(toneHz, FLAT, noise);
        size_t differences = 0;
        for (size_t n = 0; n < noise.size(); ++n) {
            if (output[n] != noise[n]) ++differences;
        }
        TEST_ASSERT_EQUAL_size_t(0, differences);
    }
}

void testTheToneNeverBoosts() {
    for (float amount : {LOW_TONE_AMOUNT, HALF_AMOUNT, FULL_AMOUNT}) {
        for (float toneHz : {TONE_AT_KNOB_MIN_HZ, MIDDLE_CORNER_HZ, TONE_AT_KNOB_MAX_HZ}) {
            for (float frequencyHz :
                 {LOWEST_PROBE_HZ, LOW_PROBE_HZ, MIDDLE_PROBE_HZ, HIGH_PROBE_HZ, HIGHEST_PROBE_HZ}) {
                TEST_ASSERT_TRUE(gainDb(toneHz, amount, frequencyHz) <= NO_BOOST_TOLERANCE_DB);
            }
        }
    }
}

void testAtAmountOneTheToneIsAHighpassAtTheCorner() {
    for (float cornerHz : {MIDDLE_CORNER_HZ, HIGH_PASS_CORNER_HZ}) {
        TEST_ASSERT_TRUE(gainDb(cornerHz, FULL_AMOUNT, cornerHz / DECADE) < DECADE_BELOW_MAX_DB);
        TEST_ASSERT_FLOAT_WITHIN(CORNER_TOLERANCE_DB, CORNER_GAIN_DB, gainDb(cornerHz, FULL_AMOUNT, cornerHz));
        TEST_ASSERT_FLOAT_WITHIN(DECADE_ABOVE_TOLERANCE_DB, 0.0f, gainDb(cornerHz, FULL_AMOUNT, cornerHz * DECADE));
    }
}

void testAfterTheInputStopsTheToneHoldsExactZerosWithinTheBound() {
    const size_t boundFrames =
        fx::test::withTailMargin(fx::test::onePoleFramesToExactZero(TONE_AT_KNOB_MIN_HZ, FULL_SCALE));
    Signal input = fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    const size_t inputEnd = input.size();
    input.resize(inputEnd + boundFrames + fx::test::framesFor(STAYS_SILENT_SECONDS), 0.0f);

    const Signal output = throughTone(TONE_AT_KNOB_MIN_HZ, TAIL_AMOUNT, input);

    for (size_t n = inputEnd + boundFrames; n < output.size(); ++n) {
        TEST_ASSERT_TRUE_MESSAGE(output[n] == 0.0f, "not exactly 0 within the tail bound");
    }
}

void testANanAmountIsFlat() {
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    const Signal output = throughTone(MIDDLE_CORNER_HZ, std::numeric_limits<float>::quiet_NaN(), noise);
    for (size_t n = 0; n < noise.size(); ++n) TEST_ASSERT_TRUE_MESSAGE(output[n] == noise[n], "not flat");
}

// A corner at 0 Hz would freeze the low-pass state and leave a DC offset of the input's first value.
void testACornerOfNanOrZeroStillCutsTheDcOffset() {
    const Signal steadyDc(fx::test::framesFor(SINE_SECONDS), 0.5f);
    for (float toneHz : {FLAT, std::numeric_limits<float>::quiet_NaN()}) {
        const Signal output = throughTone(toneHz, FULL_AMOUNT, steadyDc);
        TEST_ASSERT_TRUE(fx::test::peak(fx::test::slice(output, output.size() - 1000, 1000)) < DC_LEFT_AFTER_A_SECOND);
    }
}
}  // namespace

void runToneFilterTests() {
    RUN_TEST(testAtAmountZeroTheToneReturnsItsInputExactly);
    RUN_TEST(testTheToneNeverBoosts);
    RUN_TEST(testAtAmountOneTheToneIsAHighpassAtTheCorner);
    RUN_TEST(testANanAmountIsFlat);
    RUN_TEST(testACornerOfNanOrZeroStillCutsTheDcOffset);
    RUN_TEST(testAfterTheInputStopsTheToneHoldsExactZerosWithinTheBound);
}
