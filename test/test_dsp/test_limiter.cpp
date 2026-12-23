#include <unity.h>

#include <cmath>
#include <limits>

#include "analyzers.h"
#include "dsp/limiter.h"
#include "failure_messages.h"
#include "fx_config.h"
#include "generators.h"

using fx::dsp::Limiter;
using fx::test::Signal;

namespace {
constexpr float THRESHOLD = 0.5f;
constexpr float LOUD = 2.0f;
constexpr float LOW_NOTE_HZ = 80.0f;
constexpr float NOTE_HZ = 330.0f;
constexpr float NOTE_SECONDS = 2.0f;
constexpr uint32_t NOISE_SEED = 21;
// After this many attack times the gain has arrived.
constexpr float ATTACKS_TO_SETTLE = 4.0f;
constexpr float MS_PER_SECOND = 1000.0f;
// The held level against the threshold: the release within half a wave of the low note.
constexpr double LEVEL_TOLERANCE = 0.03;
// The third harmonic the moving gain may leave on a held low note: -50 dB.
constexpr double LARGEST_THIRD_HARMONIC = 0.00316;
// The envelope falls by ln(100) over the release time; twice the time from LOUD to the threshold is enough to be back.
constexpr float RECOVERY_SECONDS = 2.0f * fx::limiter::LIMITER_RELEASE_MS / MS_PER_SECOND;
constexpr double RECOVERED_TOLERANCE = 1e-3;

double asDouble(float x) { return static_cast<double>(x); }

Signal limited(Limiter& limiter, Signal signal) {
    for (float& sample : signal) sample = limiter.process(sample);
    return signal;
}

Signal note(float hz, float level) { return fx::test::sine(fx::test::framesFor(NOTE_SECONDS), hz, level); }

Signal settledPartOf(const Signal& signal) {
    const size_t from = fx::test::framesFor(ATTACKS_TO_SETTLE * fx::limiter::LIMITER_ATTACK_MS / MS_PER_SECOND);
    return fx::test::slice(signal, from, signal.size() - from);
}

void testUpToTheThresholdTheSignalPassesBitForBit() {
    Limiter limiter(THRESHOLD);
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(NOTE_SECONDS), THRESHOLD, NOISE_SEED);
    TEST_ASSERT_TRUE(limited(limiter, noise) == noise);
}

void assertHeldAtTheThreshold(float hz) {
    Limiter limiter(THRESHOLD);
    const double peak = asDouble(fx::test::peak(settledPartOf(limited(limiter, note(hz, LOUD)))));
    if (std::fabs(peak / asDouble(THRESHOLD) - 1.0) > LEVEL_TOLERANCE)
        fx::test::failWith("%.0f Hz: held at %.4f, expected %.4f", asDouble(hz), peak, asDouble(THRESHOLD));
}

void testAHeldLoudNoteIsHeldAtTheThreshold() { assertHeldAtTheThreshold(NOTE_HZ); }
void testAHeldLoudLowNoteIsHeldAtTheThreshold() { assertHeldAtTheThreshold(LOW_NOTE_HZ); }

void testAHeldLoudLowNoteKeepsItsWaveform() {
    Limiter limiter(THRESHOLD);
    const Signal settled = settledPartOf(limited(limiter, note(LOW_NOTE_HZ, LOUD)));
    const double third = asDouble(fx::test::amplitudeAt(settled, 3.0f * LOW_NOTE_HZ)) /
                         asDouble(fx::test::amplitudeAt(settled, LOW_NOTE_HZ));
    if (!(third <= LARGEST_THIRD_HARMONIC))
        fx::test::failWithLimit("the third harmonic over the note", third, LARGEST_THIRD_HARMONIC);
}

void testAfterALoudNoteAQuietOneComesBackToItsLevel() {
    Limiter limiter(THRESHOLD);
    limited(limiter, note(NOTE_HZ, LOUD));
    const float quiet = THRESHOLD / 2.0f;
    limited(limiter, Signal(fx::test::framesFor(RECOVERY_SECONDS), quiet));
    TEST_ASSERT_TRUE(std::fabs(asDouble(limiter.process(quiet) / quiet) - 1.0) <= RECOVERED_TOLERANCE);
}

void testTheLevelComesBackSlowly() {
    Limiter limiter(THRESHOLD);
    limited(limiter, note(NOTE_HZ, LOUD));
    const float quiet = THRESHOLD / 2.0f;
    const float held = limiter.process(quiet);
    const Signal after = limited(limiter, Signal(fx::test::framesFor(1.0f / LOW_NOTE_HZ), quiet));
    TEST_ASSERT_TRUE_MESSAGE(after.back() <= held * (1.0f + static_cast<float>(2.0 * LEVEL_TOLERANCE)),
                             "the gain moves within a wave of a low note");
}

void testANanOrInfiniteSampleDoesNotSilenceItForGood() {
    for (float broken : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
        Limiter limiter(THRESHOLD);
        limiter.process(broken);
        const float quiet = THRESHOLD / 2.0f;
        limited(limiter, Signal(fx::test::framesFor(2.0f * RECOVERY_SECONDS), quiet));
        TEST_ASSERT_TRUE(std::fabs(asDouble(limiter.process(quiet) / quiet) - 1.0) <= RECOVERED_TOLERANCE);
    }
}
}  // namespace

void runLimiterTests() {
    RUN_TEST(testUpToTheThresholdTheSignalPassesBitForBit);
    RUN_TEST(testAHeldLoudNoteIsHeldAtTheThreshold);
    RUN_TEST(testAHeldLoudLowNoteIsHeldAtTheThreshold);
    RUN_TEST(testAHeldLoudLowNoteKeepsItsWaveform);
    RUN_TEST(testAfterALoudNoteAQuietOneComesBackToItsLevel);
    RUN_TEST(testTheLevelComesBackSlowly);
    RUN_TEST(testANanOrInfiniteSampleDoesNotSilenceItForGood);
}
