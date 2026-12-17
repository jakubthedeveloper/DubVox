#include <unity.h>

#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>

#include "analyzers.h"
#include "generators.h"

using fx::test::SAMPLE_RATE_HZ_DOUBLE;
using fx::test::Signal;

namespace {
// Over a whole number of cycles the RMS of a sine is exactly A / sqrt(2); 0.1 % covers rounding.
constexpr float SINE_RMS_RELATIVE_TOLERANCE = 0.001f;
// The mean of a whole number of sine cycles is 0; what is left is float rounding.
constexpr float DC_TOLERANCE = 1e-3f;
// A Hann-windowed measurement of a whole number of cycles is exact but for rounding.
constexpr float AMPLITUDE_WHOLE_CYCLES_RELATIVE_TOLERANCE = 0.005f;
// With a broken last cycle a little of the negative-frequency image leaks in through the window.
constexpr float AMPLITUDE_BROKEN_CYCLES_RELATIVE_TOLERANCE = 0.01f;
// -60 dB relative to a 0.5 amplitude sine: what leaks from 1 kHz into 3 kHz must stay below it.
constexpr float AMPLITUDE_LEAKAGE_LIMIT = 0.0005f;
// 12.3 cycles: a rectangular window leaks about 6e-3 from 1 kHz into 3 kHz, a Hann window far less.
constexpr float HANN_LEAKAGE_LIMIT = 1e-4f;
// What is left with a Hann window over 12.3 cycles is the image at -1 kHz, far below 0.05 %.
constexpr float HANN_PRECISE_RELATIVE_TOLERANCE = 0.0005f;
// 20 * log10(0.25) = -12.041 dB; 0.05 dB covers rounding.
constexpr float GAIN_TOLERANCE_DB = 0.05f;
// Exponentially decaying noise: the Schroeder curve averages the noise out to within 3 %.
constexpr float DECAY_RELATIVE_TOLERANCE = 0.03f;
// Linear interpolation of the crossings of a sine is exact to far below 0.1 %.
constexpr float PITCH_RELATIVE_TOLERANCE = 0.001f;

constexpr uint32_t NOISE_SEED = 7;
// The measuring low-pass: a one-pole, -3 dB at its corner (20 log10(1 / sqrt 2) = -3.01 dB); its impulse-invariant
// form is within 0.02 dB of that at 1 kHz, 0.1 dB covers it and the measurement.
constexpr float LOWPASS_CORNER_HZ = 1000.0f;
constexpr float HALF_POWER_DB = -3.0103f;
constexpr float LOWPASS_CORNER_TOLERANCE_DB = 0.1f;
// A steady value through the low-pass: its time constant is 0.16 ms, so after 0.1 s nothing but rounding is left.
constexpr float STEADY_VALUE = 0.25f;
constexpr float STEADY_TOLERANCE = 1e-6f;

Signal decayingNoise(float seconds, float t60Seconds) {
    Signal signal = fx::test::whiteNoise(fx::test::framesFor(seconds), 0.5f, NOISE_SEED);
    const double decayPerSecond = std::log(1000.0) / static_cast<double>(t60Seconds);
    for (size_t n = 0; n < signal.size(); ++n) {
        const double t = static_cast<double>(n) / SAMPLE_RATE_HZ_DOUBLE;
        signal[n] = static_cast<float>(static_cast<double>(signal[n]) * std::exp(-decayPerSecond * t));
    }
    return signal;
}

void testPeakIsTheLargestAbsoluteSample() {
    const Signal signal = {0.1f, -0.7f, 0.3f};

    TEST_ASSERT_EQUAL_FLOAT(0.7f, fx::test::peak(signal));
}

void testRmsOfASineIsAmplitudeOverRootTwo() {
    const float amplitude = 0.5f;
    const float expected = amplitude / std::sqrt(2.0f);

    const Signal signal = fx::test::sine(fx::test::framesFor(1.0f), 1000.0f, amplitude);

    TEST_ASSERT_FLOAT_WITHIN(expected * SINE_RMS_RELATIVE_TOLERANCE, expected, fx::test::rms(signal));
}

void testDcOffsetIsTheMean() {
    const float offset = 0.2f;
    Signal signal = fx::test::sine(fx::test::framesFor(1.0f), 1000.0f, 0.5f);
    for (float& sample : signal) sample += offset;

    TEST_ASSERT_FLOAT_WITHIN(DC_TOLERANCE, offset, fx::test::dcOffset(signal));
}

Signal sineWithOneSample(float value) {
    Signal signal = fx::test::sine(1000, 1000.0f, 0.5f);
    signal[500] = value;
    return signal;
}

void testCleanSineHasNoNanOrInf() { TEST_ASSERT_FALSE(fx::test::containsNanOrInf(fx::test::sine(1000, 1000.0f, 0.5f))); }

void testNanIsFound() {
    TEST_ASSERT_TRUE(fx::test::containsNanOrInf(sineWithOneSample(std::numeric_limits<float>::quiet_NaN())));
}

void testPlusInfIsFound() {
    TEST_ASSERT_TRUE(fx::test::containsNanOrInf(sineWithOneSample(std::numeric_limits<float>::infinity())));
}

void testMinusInfIsFound() {
    TEST_ASSERT_TRUE(fx::test::containsNanOrInf(sineWithOneSample(-std::numeric_limits<float>::infinity())));
}

void testExactZerosAndNormalSamplesAreNoSubnormals() {
    Signal signal = fx::test::sine(1000, 1000.0f, 0.5f);
    signal[0] = 0.0f;
    signal[1] = -0.0f;
    signal[2] = FLT_MIN;
    signal[3] = -FLT_MIN;
    TEST_ASSERT_FALSE(fx::test::containsSubnormal(signal));
}

void testASubnormalIsFound() {
    const float largestDenormal = std::nextafter(FLT_MIN, 0.0f);
    const float smallestDenormal = std::numeric_limits<float>::denorm_min();
    for (float denormal : {largestDenormal, -largestDenormal, smallestDenormal, -smallestDenormal}) {
        TEST_ASSERT_TRUE(fx::test::containsSubnormal(sineWithOneSample(denormal)));
    }
}

void testPeakOfEmptyIsZero() { TEST_ASSERT_TRUE(fx::test::peak(Signal{}) == 0.0f); }

void testRmsOfEmptyIsZero() { TEST_ASSERT_TRUE(fx::test::rms(Signal{}) == 0.0f); }

void testDcOffsetOfEmptyIsZero() { TEST_ASSERT_TRUE(fx::test::dcOffset(Signal{}) == 0.0f); }

void testAmplitudeAtOfEmptyIsZero() { TEST_ASSERT_TRUE(fx::test::amplitudeAt(Signal{}, 1000.0f) == 0.0f); }

void testEmptyHasNoNanOrInf() { TEST_ASSERT_FALSE(fx::test::containsNanOrInf(Signal{})); }

void testEmptyHasNoSubnormal() { TEST_ASSERT_FALSE(fx::test::containsSubnormal(Signal{})); }

void testFirstArrivalOfEmptyIsNone() { TEST_ASSERT_FALSE(fx::test::firstArrival(Signal{}, 0.5f).has_value()); }

void testDecayTimeOfEmptyIsNone() { TEST_ASSERT_FALSE(fx::test::decayTimeSeconds(Signal{}).has_value()); }

void testPitchOfEmptyIsNone() { TEST_ASSERT_FALSE(fx::test::pitchHz(Signal{}).has_value()); }

void testAmplitudeAtMeasuresASineOfWholeCycles() {
    const float amplitude = 0.5f;
    const Signal signal = fx::test::sine(fx::test::framesFor(1.0f), 1000.0f, amplitude);

    TEST_ASSERT_FLOAT_WITHIN(AMPLITUDE_WHOLE_CYCLES_RELATIVE_TOLERANCE * amplitude, amplitude,
                             fx::test::amplitudeAt(signal, 1000.0f));
}

// A slow sine sampled at 1 kHz, as a decimated control signal is: 70 whole cycles over 10 000 frames, past several
// of the measurement's exact phasor resets.
void testAmplitudeAtMeasuresASineAtAnotherSampleRate() {
    const double sampleRateHz = 1000.0;
    const double frequencyHz = 7.0;
    const float amplitude = 0.25f;
    const size_t frames = 10000;
    Signal signal(frames);
    for (size_t n = 0; n < frames; ++n) {
        const double phase = 2.0 * fx::test::PI * frequencyHz * static_cast<double>(n) / sampleRateHz;
        signal[n] = amplitude * static_cast<float>(std::sin(phase));
    }

    TEST_ASSERT_FLOAT_WITHIN(AMPLITUDE_WHOLE_CYCLES_RELATIVE_TOLERANCE * amplitude, amplitude,
                             fx::test::amplitudeAt(signal, static_cast<float>(frequencyHz), sampleRateHz));
}

void testAmplitudeAtMeasuresASineOfBrokenCycles() {
    const float frequencyHz = 100.0f;
    const float amplitude = 0.3f;
    const float cycles = 10.5f;
    const Signal signal = fx::test::sine(fx::test::framesFor(cycles / frequencyHz), frequencyHz, amplitude);

    TEST_ASSERT_FLOAT_WITHIN(AMPLITUDE_BROKEN_CYCLES_RELATIVE_TOLERANCE * amplitude, amplitude,
                             fx::test::amplitudeAt(signal, frequencyHz));
}

Signal brokenCyclesAt1kHz() {
    const float cycles = 12.3f;
    return fx::test::sine(fx::test::framesFor(cycles / 1000.0f), 1000.0f, 0.5f);
}

void testAmplitudeAtRejectsLeakageFromBrokenCycles() {
    TEST_ASSERT_TRUE(fx::test::amplitudeAt(brokenCyclesAt1kHz(), 3000.0f) < HANN_LEAKAGE_LIMIT);
}

void testAmplitudeAtMeasuresBrokenCyclesPrecisely() {
    const float amplitude = 0.5f;

    TEST_ASSERT_FLOAT_WITHIN(HANN_PRECISE_RELATIVE_TOLERANCE * amplitude, amplitude,
                             fx::test::amplitudeAt(brokenCyclesAt1kHz(), 1000.0f));
}

void testAmplitudeAtIgnoresOtherFrequencies() {
    const Signal signal = fx::test::sine(fx::test::framesFor(1.0f), 1000.0f, 0.5f);

    TEST_ASSERT_TRUE(fx::test::amplitudeAt(signal, 3000.0f) < AMPLITUDE_LEAKAGE_LIMIT);
}

void testGainOfAQuarterIsMinusTwelveDb() {
    const float gain = 0.25f;
    const float expectedDb = 20.0f * std::log10(gain);
    const Signal input = fx::test::sine(fx::test::framesFor(1.0f), 1000.0f, 0.5f);
    Signal output = input;
    for (float& sample : output) sample *= gain;

    TEST_ASSERT_FLOAT_WITHIN(GAIN_TOLERANCE_DB, expectedDb, fx::test::gainDbAt(input, output, 1000.0f));
}

void testFirstArrivalFindsTheImpulse() {
    const size_t atFrame = fx::test::framesFor(0.1f);
    const Signal signal = fx::test::impulse(fx::test::framesFor(1.0f), atFrame);

    const auto arrival = fx::test::firstArrival(signal, 0.5f);

    TEST_ASSERT_TRUE(arrival.has_value());
    TEST_ASSERT_EQUAL_size_t(atFrame, *arrival);
}

void testFirstArrivalOfSilenceIsNone() {
    TEST_ASSERT_FALSE(fx::test::firstArrival(fx::test::silence(fx::test::framesFor(1.0f)), 0.5f).has_value());
}

void testDecayTimeOfAShortDecay() {
    const float t60Seconds = 0.5f;

    const auto decay = fx::test::decayTimeSeconds(decayingNoise(1.5f, t60Seconds));

    TEST_ASSERT_TRUE(decay.has_value());
    TEST_ASSERT_FLOAT_WITHIN(DECAY_RELATIVE_TOLERANCE * t60Seconds, t60Seconds, *decay);
}

void testDecayTimeOfALongDecay() {
    const float t60Seconds = 1.0f;

    const auto decay = fx::test::decayTimeSeconds(decayingNoise(3.0f, t60Seconds));

    TEST_ASSERT_TRUE(decay.has_value());
    TEST_ASSERT_FLOAT_WITHIN(DECAY_RELATIVE_TOLERANCE * t60Seconds, t60Seconds, *decay);
}

void testDecayTimeOfASteadySoundIsNone() {
    const Signal steady = fx::test::whiteNoise(fx::test::framesFor(1.0f), 0.5f, NOISE_SEED);

    TEST_ASSERT_FALSE(fx::test::decayTimeSeconds(steady).has_value());
}

void testDecayTimeOfSilenceIsNone() {
    TEST_ASSERT_FALSE(fx::test::decayTimeSeconds(fx::test::silence(fx::test::framesFor(1.0f))).has_value());
}

void assertPitchOfSine(float frequencyHz, float seconds, float phaseRadians) {
    const Signal signal = fx::test::sine(fx::test::framesFor(seconds), frequencyHz, 0.5f, phaseRadians);

    const auto pitch = fx::test::pitchHz(signal);

    TEST_ASSERT_TRUE(pitch.has_value());
    TEST_ASSERT_FLOAT_WITHIN(PITCH_RELATIVE_TOLERANCE * frequencyHz, frequencyHz, *pitch);
}

void testPitchOf110HzSine() { assertPitchOfSine(110.0f, 0.5f, 0.0f); }

void testPitchOf440HzSine() { assertPitchOfSine(440.0f, 0.5f, 0.0f); }

// Two cycles in 5 ms, crossings off the frames: whole-frame crossings would be about 0.8 % off.
void testPitchInterpolatesBetweenFrames() { assertPitchOfSine(440.0f, 0.005f, 0.4f); }

void testPitchOfSilenceIsNone() {
    TEST_ASSERT_FALSE(fx::test::pitchHz(fx::test::silence(fx::test::framesFor(0.5f))).has_value());
}

void testLowpassedOfEmptyIsEmpty() { TEST_ASSERT_TRUE(fx::test::lowpassed(Signal{}, LOWPASS_CORNER_HZ).empty()); }

void testLowpassedPassesASteadyValueUnchanged() {
    const Signal output = fx::test::lowpassed(Signal(fx::test::framesFor(0.1f), STEADY_VALUE), LOWPASS_CORNER_HZ);
    TEST_ASSERT_FLOAT_WITHIN(STEADY_TOLERANCE, STEADY_VALUE, output.back());
}

void testLowpassedIsHalfThePowerAtItsCorner() {
    const Signal input = fx::test::sine(fx::test::framesFor(1.0f), LOWPASS_CORNER_HZ, 0.5f);
    const Signal output = fx::test::lowpassed(input, LOWPASS_CORNER_HZ);
    TEST_ASSERT_FLOAT_WITHIN(LOWPASS_CORNER_TOLERANCE_DB, HALF_POWER_DB,
                             fx::test::gainDbAt(input, output, LOWPASS_CORNER_HZ));
}

void testPitchOfAConstantIsNone() {
    TEST_ASSERT_FALSE(fx::test::pitchHz(Signal(fx::test::framesFor(0.5f), 0.25f)).has_value());
}
}  // namespace

void runAnalyzerTests() {
    RUN_TEST(testPeakIsTheLargestAbsoluteSample);
    RUN_TEST(testRmsOfASineIsAmplitudeOverRootTwo);
    RUN_TEST(testDcOffsetIsTheMean);
    RUN_TEST(testCleanSineHasNoNanOrInf);
    RUN_TEST(testNanIsFound);
    RUN_TEST(testPlusInfIsFound);
    RUN_TEST(testMinusInfIsFound);
    RUN_TEST(testExactZerosAndNormalSamplesAreNoSubnormals);
    RUN_TEST(testASubnormalIsFound);
    RUN_TEST(testPeakOfEmptyIsZero);
    RUN_TEST(testRmsOfEmptyIsZero);
    RUN_TEST(testDcOffsetOfEmptyIsZero);
    RUN_TEST(testAmplitudeAtOfEmptyIsZero);
    RUN_TEST(testEmptyHasNoNanOrInf);
    RUN_TEST(testEmptyHasNoSubnormal);
    RUN_TEST(testFirstArrivalOfEmptyIsNone);
    RUN_TEST(testDecayTimeOfEmptyIsNone);
    RUN_TEST(testPitchOfEmptyIsNone);
    RUN_TEST(testAmplitudeAtMeasuresASineOfWholeCycles);
    RUN_TEST(testAmplitudeAtMeasuresASineAtAnotherSampleRate);
    RUN_TEST(testAmplitudeAtMeasuresASineOfBrokenCycles);
    RUN_TEST(testAmplitudeAtRejectsLeakageFromBrokenCycles);
    RUN_TEST(testAmplitudeAtMeasuresBrokenCyclesPrecisely);
    RUN_TEST(testAmplitudeAtIgnoresOtherFrequencies);
    RUN_TEST(testGainOfAQuarterIsMinusTwelveDb);
    RUN_TEST(testFirstArrivalFindsTheImpulse);
    RUN_TEST(testFirstArrivalOfSilenceIsNone);
    RUN_TEST(testDecayTimeOfAShortDecay);
    RUN_TEST(testDecayTimeOfALongDecay);
    RUN_TEST(testDecayTimeOfASteadySoundIsNone);
    RUN_TEST(testDecayTimeOfSilenceIsNone);
    RUN_TEST(testPitchOf110HzSine);
    RUN_TEST(testPitchOf440HzSine);
    RUN_TEST(testPitchInterpolatesBetweenFrames);
    RUN_TEST(testPitchOfSilenceIsNone);
    RUN_TEST(testPitchOfAConstantIsNone);
    RUN_TEST(testLowpassedOfEmptyIsEmpty);
    RUN_TEST(testLowpassedPassesASteadyValueUnchanged);
    RUN_TEST(testLowpassedIsHalfThePowerAtItsCorner);
}
