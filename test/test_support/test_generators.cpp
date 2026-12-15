#include <unity.h>

#include <cmath>
#include <cstddef>

#include "analyzers.h"
#include "click_detector.h"
#include "generators.h"

using fx::test::PI;
using fx::test::SAMPLE_RATE_HZ_DOUBLE;
using fx::test::Signal;

namespace {
// A float sample of a value up to 1 is exact to about 6e-8; 1e-6 leaves room for the sine itself.
constexpr float SAMPLE_TOLERANCE = 1e-6f;
// 44100 uniform samples: the standard error of the mean is a / sqrt(3 * 44100) = 0.0027 a.
constexpr float NOISE_DC_RELATIVE_TOLERANCE = 0.01f;
// The standard error of the RMS of 44100 uniform samples is about 0.3 %; 2 % is far beyond chance.
constexpr float NOISE_RMS_RELATIVE_TOLERANCE = 0.02f;
// 20 ms of an exponential sweep spans up to 2.3 % of frequency; its average is within 3 %.
constexpr float SWEEP_PITCH_RELATIVE_TOLERANCE = 0.03f;
// The peak of a sampled sine lies a fraction of a sample from the true crest.
constexpr float SWEEP_PEAK_RELATIVE_TOLERANCE = 0.01f;

float expectedSine(size_t frame, double frequencyHz, double amplitude, double phase) {
    return static_cast<float>(
        amplitude * std::sin(2.0 * PI * frequencyHz * static_cast<double>(frame) / SAMPLE_RATE_HZ_DOUBLE + phase));
}

float raisedCosineGain(size_t fadeIndex, size_t fadeFrames) {
    return static_cast<float>(0.5 - 0.5 * std::cos(PI * static_cast<double>(fadeIndex) /
                                                   static_cast<double>(fadeFrames)));
}

void testSilenceIsExactZeros() {
    const Signal signal = fx::test::silence(1000);

    TEST_ASSERT_EQUAL_size_t(1000, signal.size());
    for (float sample : signal) {
        TEST_ASSERT_TRUE(sample == 0.0f);
    }
}

void testImpulseIsOneSampleAmongExactZeros() {
    const size_t frames = 1000;
    const size_t atFrame = 123;
    const float amplitude = 0.75f;

    const Signal signal = fx::test::impulse(frames, atFrame, amplitude);

    TEST_ASSERT_EQUAL_size_t(frames, signal.size());
    for (size_t n = 0; n < frames; ++n) {
        TEST_ASSERT_TRUE(signal[n] == (n == atFrame ? amplitude : 0.0f));
    }
}

void testSineMatchesTheFormula() {
    const float frequencyHz = 1000.0f;
    const float amplitude = 0.5f;
    const float phase = 0.3f;

    const Signal signal = fx::test::sine(fx::test::framesFor(1.0f), frequencyHz, amplitude, phase);

    for (size_t frame : {size_t{0}, size_t{1}, size_t{1000}, size_t{44099}}) {
        TEST_ASSERT_FLOAT_WITHIN(SAMPLE_TOLERANCE,
                                 expectedSine(frame, frequencyHz, amplitude, static_cast<double>(phase)),
                                 signal[frame]);
    }
}

void testSineBurstIsSilentOutsideTheBurst() {
    const size_t burstStart = 1000;
    const size_t burstFrames = 3000;

    const Signal signal = fx::test::sineBurst(5000, 440.0f, 0.5f, burstStart, burstFrames, 500);

    for (size_t n = 0; n < burstStart; ++n) TEST_ASSERT_TRUE(signal[n] == 0.0f);
    for (size_t n = burstStart + burstFrames; n < signal.size(); ++n) TEST_ASSERT_TRUE(signal[n] == 0.0f);
}

void testSineBurstIsTheSineBetweenItsFades() {
    const float frequencyHz = 440.0f;
    const float amplitude = 0.5f;
    const size_t burstStart = 1000;
    const size_t burstFrames = 3000;
    const size_t fadeFrames = 500;

    const Signal signal =
        fx::test::sineBurst(5000, frequencyHz, amplitude, burstStart, burstFrames, fadeFrames);

    for (size_t i = fadeFrames; i < burstFrames - fadeFrames; ++i) {
        TEST_ASSERT_FLOAT_WITHIN(SAMPLE_TOLERANCE, expectedSine(i, frequencyHz, amplitude, 0.0),
                                 signal[burstStart + i]);
    }
}

void testSineBurstFadesFollowTheRaisedCosine() {
    const float frequencyHz = 440.0f;
    const float amplitude = 0.5f;
    const size_t burstStart = 1000;
    const size_t burstFrames = 3000;
    const size_t fadeFrames = 500;

    const Signal signal =
        fx::test::sineBurst(5000, frequencyHz, amplitude, burstStart, burstFrames, fadeFrames);

    for (size_t i = 0; i < fadeFrames; ++i) {
        const float fadeIn = raisedCosineGain(i, fadeFrames) * expectedSine(i, frequencyHz, amplitude, 0.0);
        TEST_ASSERT_FLOAT_WITHIN(SAMPLE_TOLERANCE, fadeIn, signal[burstStart + i]);

        const size_t fromEnd = burstFrames - 1 - i;
        const float fadeOut =
            raisedCosineGain(i, fadeFrames) * expectedSine(fromEnd, frequencyHz, amplitude, 0.0);
        TEST_ASSERT_FLOAT_WITHIN(SAMPLE_TOLERANCE, fadeOut, signal[burstStart + fromEnd]);
    }
}

void testSineBurstWithoutFadesHasHardEdges() {
    const float frequencyHz = 440.0f;
    const float amplitude = 0.5f;
    const size_t burstStart = 1000;
    const size_t burstFrames = 3000;

    const Signal signal = fx::test::sineBurst(5000, frequencyHz, amplitude, burstStart, burstFrames, 0);

    // The sine starts at phase 0, so its first frame is 0 with or without a fade; the second
    // frame and the last one (well off zero) show that neither edge is faded.
    const size_t second = 1;
    const size_t last = burstFrames - 1;
    TEST_ASSERT_FLOAT_WITHIN(SAMPLE_TOLERANCE, expectedSine(0, frequencyHz, amplitude, 0.0), signal[burstStart]);
    TEST_ASSERT_FLOAT_WITHIN(SAMPLE_TOLERANCE, expectedSine(second, frequencyHz, amplitude, 0.0),
                             signal[burstStart + second]);
    TEST_ASSERT_FLOAT_WITHIN(SAMPLE_TOLERANCE, expectedSine(last, frequencyHz, amplitude, 0.0),
                             signal[burstStart + last]);
    TEST_ASSERT_TRUE(std::fabs(signal[burstStart + last]) > 0.1f * amplitude);
}

void testRampRisesByItsStepEveryFrame() {
    const size_t frames = 100;
    const double start = -0.25;
    const double step = 0.005;

    const Signal signal = fx::test::ramp(frames, static_cast<float>(start), static_cast<float>(step));

    TEST_ASSERT_EQUAL_size_t(frames, signal.size());
    for (size_t n = 0; n < frames; ++n) {
        const double expected = static_cast<double>(static_cast<float>(start)) +
                                static_cast<double>(static_cast<float>(step)) * static_cast<double>(n);
        TEST_ASSERT_TRUE(signal[n] == static_cast<float>(expected));
    }
}

void testWhiteNoiseIsTheSameForTheSameSeed() {
    const Signal first = fx::test::whiteNoise(10000, 0.5f, 1234);
    const Signal second = fx::test::whiteNoise(10000, 0.5f, 1234);

    TEST_ASSERT_TRUE(first == second);
}

void testWhiteNoiseDiffersForDifferentSeeds() {
    const Signal first = fx::test::whiteNoise(10000, 0.5f, 1234);
    const Signal second = fx::test::whiteNoise(10000, 0.5f, 1235);

    TEST_ASSERT_FALSE(first == second);
}

void testWhiteNoiseFromSeedZeroIsNotSilent() {
    const Signal signal = fx::test::whiteNoise(10000, 0.5f, 0);

    TEST_ASSERT_TRUE(fx::test::rms(signal) > 0.1f);
}

// Worked out by hand: state = state * 1664525 + 1013904223 (mod 2^32), level = state >> 8,
// sample = (2 * level + 1) / 2^24 - 1. Each value is exact in float.
void testWhiteNoiseFromSeedOneStartsWithKnownValues() {
    // state 1015568748, level 3967065
    const float first = -8843085.0f / 16777216.0f;
    // state 1586005467, level 6195333
    const float second = -4386549.0f / 16777216.0f;
    // state 2165703038, level 8459777
    const float third = 142339.0f / 16777216.0f;

    const Signal signal = fx::test::whiteNoise(3, 1.0f, 1);

    TEST_ASSERT_TRUE(signal[0] == first);
    TEST_ASSERT_TRUE(signal[1] == second);
    TEST_ASSERT_TRUE(signal[2] == third);
}

void testWhiteNoiseStaysWithinItsAmplitude() {
    const float amplitude = 0.3f;

    const Signal signal = fx::test::whiteNoise(fx::test::framesFor(1.0f), amplitude, 42);

    for (float sample : signal) {
        TEST_ASSERT_TRUE(sample >= -amplitude && sample <= amplitude);
    }
}

void testWhiteNoiseIsUniformWithoutDc() {
    const float amplitude = 0.3f;
    const float expectedRms = amplitude / std::sqrt(3.0f);

    const Signal signal = fx::test::whiteNoise(fx::test::framesFor(1.0f), amplitude, 42);

    TEST_ASSERT_FLOAT_WITHIN(NOISE_DC_RELATIVE_TOLERANCE * amplitude, 0.0f, fx::test::dcOffset(signal));
    TEST_ASSERT_FLOAT_WITHIN(NOISE_RMS_RELATIVE_TOLERANCE * expectedRms, expectedRms, fx::test::rms(signal));
}

void testSweepMovesExponentiallyFromStartToEnd() {
    const float startHz = 200.0f;
    const float endHz = 2000.0f;
    const float geometricMeanHz = std::sqrt(startHz * endHz);
    const Signal signal = fx::test::sweep(fx::test::framesFor(2.0f), startHz, endHz, 0.5f);
    const size_t window = fx::test::framesFor(0.02f);

    const auto first = fx::test::pitchHz(fx::test::slice(signal, 0, window));
    const auto middle = fx::test::pitchHz(fx::test::slice(signal, signal.size() / 2 - window / 2, window));
    const auto last = fx::test::pitchHz(fx::test::slice(signal, signal.size() - window, window));

    TEST_ASSERT_TRUE(first.has_value() && middle.has_value() && last.has_value());
    TEST_ASSERT_FLOAT_WITHIN(SWEEP_PITCH_RELATIVE_TOLERANCE * startHz, startHz, *first);
    TEST_ASSERT_FLOAT_WITHIN(SWEEP_PITCH_RELATIVE_TOLERANCE * geometricMeanHz, geometricMeanHz, *middle);
    TEST_ASSERT_FLOAT_WITHIN(SWEEP_PITCH_RELATIVE_TOLERANCE * endHz, endHz, *last);
}

void testSweepKeepsItsAmplitude() {
    const float amplitude = 0.5f;

    const Signal signal = fx::test::sweep(fx::test::framesFor(2.0f), 200.0f, 2000.0f, amplitude);

    TEST_ASSERT_FLOAT_WITHIN(SWEEP_PEAK_RELATIVE_TOLERANCE * amplitude, amplitude, fx::test::peak(signal));
}

void testSweepHasNoClick() {
    const float endHz = 2000.0f;

    const Signal signal = fx::test::sweep(fx::test::framesFor(2.0f), 200.0f, endHz, 0.5f);

    TEST_ASSERT_FALSE(fx::test::detectClicks(signal, endHz).found);
}
}  // namespace

void runGeneratorTests() {
    RUN_TEST(testSilenceIsExactZeros);
    RUN_TEST(testImpulseIsOneSampleAmongExactZeros);
    RUN_TEST(testSineMatchesTheFormula);
    RUN_TEST(testSineBurstIsSilentOutsideTheBurst);
    RUN_TEST(testSineBurstIsTheSineBetweenItsFades);
    RUN_TEST(testSineBurstFadesFollowTheRaisedCosine);
    RUN_TEST(testSineBurstWithoutFadesHasHardEdges);
    RUN_TEST(testRampRisesByItsStepEveryFrame);
    RUN_TEST(testWhiteNoiseIsTheSameForTheSameSeed);
    RUN_TEST(testWhiteNoiseDiffersForDifferentSeeds);
    RUN_TEST(testWhiteNoiseFromSeedZeroIsNotSilent);
    RUN_TEST(testWhiteNoiseFromSeedOneStartsWithKnownValues);
    RUN_TEST(testWhiteNoiseStaysWithinItsAmplitude);
    RUN_TEST(testWhiteNoiseIsUniformWithoutDc);
    RUN_TEST(testSweepMovesExponentiallyFromStartToEnd);
    RUN_TEST(testSweepKeepsItsAmplitude);
    RUN_TEST(testSweepHasNoClick);
}
