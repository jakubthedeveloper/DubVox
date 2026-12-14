#include <unity.h>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>

#include "analyzers.h"
#include "audio_signal.h"
#include "dsp/one_pole_lowpass.h"
#include "fx_config.h"
#include "generators.h"
#include "tail_bounds.h"

using fx::dsp::OnePoleLowpass;
using fx::test::Signal;

namespace {
constexpr float FULL_SCALE = 1.0f;
constexpr float CONSTANT_INPUT = 0.5f;
// Many time constants of the lowest corner (0.8 ms at 200 Hz).
constexpr float SETTLE_SECONDS = 0.1f;
// Float rounding of a settled state.
constexpr float DC_TOLERANCE = 1e-5f;
constexpr float CORNER_GAIN_DB = -3.0103f;
// The prewarped bilinear corner is exact; what is left is the window of the measurement and float rounding.
constexpr float CORNER_GAIN_TOLERANCE_DB = 0.05f;
constexpr float SINE_SECONDS = 1.0f;
constexpr float LOW_CORNER_HZ = 200.0f;
constexpr float MIDDLE_CORNER_HZ = 1000.0f;
constexpr float HIGH_CORNER_HZ = 8000.0f;
constexpr size_t JUMP_EVERY_FRAMES = fx::audio::BLOCK_FRAMES;
constexpr float NOISE_SECONDS = 1.0f;
constexpr uint32_t NOISE_SEED = 23;
// Float rounding only: the state stays a mix of past inputs for corners up to a quarter of the sample rate.
constexpr float PEAK_TOLERANCE = 1e-5f;
constexpr float SAMPLE_RATE_HZ = static_cast<float>(fx::audio::SAMPLE_RATE_HZ);
// Corners at and above half the sample rate, where tan(pi fc / fs) has its pole or wraps around.
constexpr float AT_HALF_THE_SAMPLE_RATE_HZ = 0.5f * SAMPLE_RATE_HZ;
constexpr float AT_THREE_QUARTERS_OF_THE_SAMPLE_RATE_HZ = 0.75f * SAMPLE_RATE_HZ;
// At the highest corner kept (0.45 fs) the impulse response has an L1 norm of about 1.73, the most it can
// raise a peak; anything kept below fs / 2 stays bounded like this.
constexpr float HIGHEST_CORNER_PEAK_GAIN = 2.0f;
constexpr float TAIL_NOISE_SECONDS = 0.1f;
constexpr float TAIL_SECONDS = 10.0f;
constexpr size_t IMPULSE_RESPONSE_FRAMES = 2000;

Signal throughLowpass(OnePoleLowpass& lowpass, const Signal& input) {
    Signal output;
    output.reserve(input.size());
    for (float sample : input) output.push_back(lowpass.process(sample));
    return output;
}

void testAConstantInputSettlesToTheSameConstant() {
    for (float corner : {LOW_CORNER_HZ, MIDDLE_CORNER_HZ, HIGH_CORNER_HZ}) {
        OnePoleLowpass lowpass;
        lowpass.setCornerHz(corner);
        const Signal output = throughLowpass(lowpass, Signal(fx::test::framesFor(SETTLE_SECONDS), CONSTANT_INPUT));
        TEST_ASSERT_FLOAT_WITHIN(DC_TOLERANCE, CONSTANT_INPUT, output.back());
    }
}

void testTheGainAtTheCornerIsMinusThreeDecibels() {
    for (float corner : {LOW_CORNER_HZ, MIDDLE_CORNER_HZ, HIGH_CORNER_HZ}) {
        OnePoleLowpass lowpass;
        lowpass.setCornerHz(corner);
        const Signal input = fx::test::sine(fx::test::framesFor(SINE_SECONDS), corner, FULL_SCALE);
        const Signal output = throughLowpass(lowpass, input);
        TEST_ASSERT_FLOAT_WITHIN(CORNER_GAIN_TOLERANCE_DB, CORNER_GAIN_DB, fx::test::gainDbAt(input, output, corner));
    }
}

void testACornerJumpingEveryBlockStaysFiniteAndBounded() {
    OnePoleLowpass lowpass;
    const Signal input = fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    Signal output;
    output.reserve(input.size());
    for (size_t n = 0; n < input.size(); ++n) {
        if (n % JUMP_EVERY_FRAMES == 0) {
            lowpass.setCornerHz((n / JUMP_EVERY_FRAMES) % 2 == 0 ? LOW_CORNER_HZ : HIGH_CORNER_HZ);
        }
        output.push_back(lowpass.process(input[n]));
    }
    TEST_ASSERT_FALSE(fx::test::containsNanOrInf(output));
    TEST_ASSERT_TRUE(fx::test::peak(output) > 0.0f);
    TEST_ASSERT_TRUE(fx::test::peak(output) <= fx::test::peak(input) + PEAK_TOLERANCE);
}
void testACornerAtOrAboveHalfTheSampleRateStaysFiniteAndBounded() {
    const Signal input = fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    const float infinity = std::numeric_limits<float>::infinity();
    const float corners[] = {AT_HALF_THE_SAMPLE_RATE_HZ, AT_THREE_QUARTERS_OF_THE_SAMPLE_RATE_HZ, SAMPLE_RATE_HZ,
                             infinity};
    for (float corner : corners) {
        OnePoleLowpass lowpass;
        lowpass.setCornerHz(corner);
        const Signal output = throughLowpass(lowpass, input);
        TEST_ASSERT_FALSE(fx::test::containsNanOrInf(output));
        TEST_ASSERT_TRUE(fx::test::peak(output) <= HIGHEST_CORNER_PEAK_GAIN * fx::test::peak(input));
    }
}

struct TailRun {
    OnePoleLowpass lowpass;
    Signal output;
    // From here on the output must be exactly 0: the one-pole's provable bound with the margin.
    size_t zeroFrom;
};

// Full-scale noise at the lowest corner, then 10 s of silence.
TailRun noiseThenSilence() {
    TailRun run;
    run.lowpass.setCornerHz(LOW_CORNER_HZ);
    Signal input = fx::test::whiteNoise(fx::test::framesFor(TAIL_NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    const size_t silenceStart = input.size();
    run.zeroFrom = silenceStart + fx::test::withTailMargin(fx::test::onePoleFramesToExactZero(
                                      LOW_CORNER_HZ, static_cast<double>(fx::test::peak(input))));
    input.resize(silenceStart + fx::test::framesFor(TAIL_SECONDS), 0.0f);
    run.output = throughLowpass(run.lowpass, input);
    return run;
}

void testAfterNoiseTheOutputEndsInExactZeros() {
    const TailRun run = noiseThenSilence();
    for (size_t n = run.zeroFrom; n < run.output.size(); ++n) {
        TEST_ASSERT_TRUE_MESSAGE(run.output[n] == 0.0f, "not exactly 0");
    }
}

// The state was exactly 0, not a denormal that an impulse would add to.
void testAfterTheTailAnImpulseGivesTheResponseOfANewFilter() {
    TailRun run = noiseThenSilence();
    OnePoleLowpass fresh;
    fresh.setCornerHz(LOW_CORNER_HZ);
    const Signal impulse = fx::test::impulse(IMPULSE_RESPONSE_FRAMES, 0);
    const Signal expected = throughLowpass(fresh, impulse);
    const Signal actual = throughLowpass(run.lowpass, impulse);
    for (size_t n = 0; n < expected.size(); ++n) {
        TEST_ASSERT_TRUE_MESSAGE(actual[n] == expected[n], "not the impulse response of a new filter");
    }
}
}  // namespace

void runOnePoleLowpassTests() {
    RUN_TEST(testAConstantInputSettlesToTheSameConstant);
    RUN_TEST(testTheGainAtTheCornerIsMinusThreeDecibels);
    RUN_TEST(testACornerJumpingEveryBlockStaysFiniteAndBounded);
    RUN_TEST(testACornerAtOrAboveHalfTheSampleRateStaysFiniteAndBounded);
    RUN_TEST(testAfterNoiseTheOutputEndsInExactZeros);
    RUN_TEST(testAfterTheTailAnImpulseGivesTheResponseOfANewFilter);
}
