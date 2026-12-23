#include <unity.h>

#include <cmath>
#include <initializer_list>

#include "analyzers.h"
#include "effects/output_stage.h"
#include "failure_messages.h"
#include "fx_config.h"
#include "generators.h"

using fx::effects::OutputStage;
using fx::test::Signal;

namespace {
constexpr float LOUD = 0.29f;  // two of these stay under the threshold
constexpr float QUIET = 0.1f;
constexpr float SINE_HZ = 220.0f;
// The repeats and the reverb together: over twice full scale, as loud as a build-up in CHAOS gets, and more.
constexpr float LOUD_SINE_LEVEL = 1.2f;
constexpr float SINE_SECONDS = 1.0f;
constexpr float SETTLED_SECONDS = 0.5f;
// The third harmonic of a held loud sound: -50 dB. The soft clip alone gives about -14 dB here.
constexpr double LARGEST_THIRD_HARMONIC = 0.00316;

void testUpToTheLimiterTheOutputIsTheSumOfRepeatsAndReverb() {
    OutputStage output;
    for (float repeats : {0.0f, QUIET, -LOUD, LOUD}) {
        for (float reverb : {0.0f, -QUIET, LOUD, -LOUD}) {
            TEST_ASSERT_TRUE_MESSAGE(output.process(repeats, reverb) == repeats + reverb, "not repeats + reverb");
        }
    }
}

Signal loudSineThroughTheOutput() {
    OutputStage output;
    Signal signal = fx::test::sine(fx::test::framesFor(SINE_SECONDS), SINE_HZ, LOUD_SINE_LEVEL);
    for (float& sample : signal) sample = output.process(sample, sample);
    return signal;
}

void testALoudSoundNeverGoesOverTheCeilingEvenAtItsStart() {
    TEST_ASSERT_TRUE(fx::test::peak(loudSineThroughTheOutput()) <= fx::output::OUTPUT_CEILING);
}

void testAHeldLoudSoundIsTurnedDownNotBent() {
    const Signal output = loudSineThroughTheOutput();
    const size_t from = fx::test::framesFor(SETTLED_SECONDS);
    const Signal settled = fx::test::slice(output, from, output.size() - from);
    const double third = static_cast<double>(fx::test::amplitudeAt(settled, 3.0f * SINE_HZ)) /
                         static_cast<double>(fx::test::amplitudeAt(settled, SINE_HZ));
    if (!(third <= LARGEST_THIRD_HARMONIC))
        fx::test::failWithLimit("the third harmonic over the tone", third, LARGEST_THIRD_HARMONIC);
}
}  // namespace

void runOutputStageTests() {
    RUN_TEST(testUpToTheLimiterTheOutputIsTheSumOfRepeatsAndReverb);
    RUN_TEST(testALoudSoundNeverGoesOverTheCeilingEvenAtItsStart);
    RUN_TEST(testAHeldLoudSoundIsTurnedDownNotBent);
}
