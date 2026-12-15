#include <unity.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "analyzers.h"
#include "audio_signal.h"
#include "dsp/one_pole_highpass.h"
#include "fx_config.h"
#include "generators.h"
#include "tail_bounds.h"

using fx::dsp::OnePoleHighpass;
using fx::test::Signal;

namespace {
constexpr float FULL_SCALE = 1.0f;
// The corners the box uses: the send high-pass and the loop high-pass.
constexpr float CORNERS_HZ[] = {fx::delay::SEND_HIGHPASS_HZ, fx::delay::DELAY_LOOP_HIGHPASS_HZ};
constexpr float CORNER_GAIN_DB = -3.0103f;
// The prewarped bilinear corner is exact; what is left is the window of the measurement and float rounding.
constexpr float CORNER_GAIN_TOLERANCE_DB = 0.05f;
// A one-pole falls 20 dB per decade: 20.04 dB at a tenth of the corner.
constexpr float TENTH_OF_THE_CORNER_MIN_CUT_DB = 19.0f;
constexpr float DECADE = 10.0f;
// 0.043 dB down at ten times the corner.
constexpr float TEN_TIMES_THE_CORNER_TOLERANCE_DB = 0.1f;
// Two sines measured over the same windows: float rounding and window leakage stay far below this.
constexpr float NEVER_ABOVE_TOLERANCE_DB = 0.001f;
constexpr float SWEEP_LOWEST_HZ = 30.0f;
constexpr float SWEEP_HIGHEST_HZ = 20000.0f;
constexpr int SWEEP_POINTS = 40;
constexpr float SINE_SECONDS = 2.0f;
// Many time constants of the lowest corner (2 ms at 80 Hz) before the measured stretch.
constexpr float SETTLE_SECONDS = 0.2f;
constexpr float TAIL_NOISE_SECONDS = 0.1f;
constexpr float TAIL_SECONDS = 2.0f;
constexpr uint32_t NOISE_SEED = 29;

Signal throughHighpass(float cornerHz, const Signal& input) {
    OnePoleHighpass highpass;
    highpass.setCornerHz(cornerHz);
    Signal output;
    output.reserve(input.size());
    for (float sample : input) output.push_back(highpass.process(sample));
    return output;
}

// The gain at `hz` over the settled stretch of a sine.
float gainDbAt(float cornerHz, float hz) {
    const Signal input = fx::test::sine(fx::test::framesFor(SINE_SECONDS), hz, FULL_SCALE);
    const Signal output = throughHighpass(cornerHz, input);
    const size_t settle = fx::test::framesFor(SETTLE_SECONDS);
    const size_t measured = input.size() - settle;
    return fx::test::gainDbAt(fx::test::slice(input, settle, measured), fx::test::slice(output, settle, measured), hz);
}

void failWithGain(const char* what, float cornerHz, float hz, float gainDb) {
    char message[120];
    std::snprintf(message, sizeof message, "%s: corner %.0f Hz, %.1f Hz gives %.4f dB", what,
                  static_cast<double>(cornerHz), static_cast<double>(hz), static_cast<double>(gainDb));
    TEST_FAIL_MESSAGE(message);
}

void testTheGainAtTheCornerIsMinusThreeDecibels() {
    for (float corner : CORNERS_HZ) {
        const float gain = gainDbAt(corner, corner);
        if (std::fabs(gain - CORNER_GAIN_DB) > CORNER_GAIN_TOLERANCE_DB)
            failWithGain("not -3 dB", corner, corner, gain);
    }
}

void testATenthOfTheCornerIsCutByNineteenDecibelsAtLeast() {
    for (float corner : CORNERS_HZ) {
        const float gain = gainDbAt(corner, corner / DECADE);
        if (gain > -TENTH_OF_THE_CORNER_MIN_CUT_DB) failWithGain("not cut enough", corner, corner / DECADE, gain);
    }
}

void testTenTimesTheCornerPassesWithinATenthOfADecibel() {
    for (float corner : CORNERS_HZ) {
        const float gain = gainDbAt(corner, corner * DECADE);
        if (std::fabs(gain) > TEN_TIMES_THE_CORNER_TOLERANCE_DB)
            failWithGain("not flat", corner, corner * DECADE, gain);
    }
}

void testItNeverBoostsAnyFrequency() {
    for (float corner : CORNERS_HZ) {
        for (int point = 0; point < SWEEP_POINTS; ++point) {
            const float share = static_cast<float>(point) / static_cast<float>(SWEEP_POINTS - 1);
            const float hz = SWEEP_LOWEST_HZ * std::pow(SWEEP_HIGHEST_HZ / SWEEP_LOWEST_HZ, share);
            const float gain = gainDbAt(corner, hz);
            if (gain > NEVER_ABOVE_TOLERANCE_DB) failWithGain("a boost", corner, hz, gain);
        }
    }
}

// A one-pole high-pass is the input minus a one-pole low-pass with the same state recursion: the low-pass bound holds.
void testAfterNoiseTheOutputEndsInExactZeros() {
    for (float corner : CORNERS_HZ) {
        Signal input = fx::test::whiteNoise(fx::test::framesFor(TAIL_NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
        const size_t silenceStart = input.size();
        const size_t zeroFrom = silenceStart + fx::test::withTailMargin(fx::test::onePoleFramesToExactZero(
                                                   corner, static_cast<double>(fx::test::peak(input))));
        input.resize(silenceStart + fx::test::framesFor(TAIL_SECONDS), 0.0f);
        TEST_ASSERT_TRUE(zeroFrom < input.size());
        const Signal output = throughHighpass(corner, input);
        for (size_t n = zeroFrom; n < output.size(); ++n) TEST_ASSERT_TRUE_MESSAGE(output[n] == 0.0f, "not exactly 0");
    }
}
}  // namespace

void runOnePoleHighpassTests() {
    RUN_TEST(testTheGainAtTheCornerIsMinusThreeDecibels);
    RUN_TEST(testATenthOfTheCornerIsCutByNineteenDecibelsAtLeast);
    RUN_TEST(testTenTimesTheCornerPassesWithinATenthOfADecibel);
    RUN_TEST(testItNeverBoostsAnyFrequency);
    RUN_TEST(testAfterNoiseTheOutputEndsInExactZeros);
}
