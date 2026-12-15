#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

#include "audio_signal.h"
#include "dsp/gated_hiss.h"
#include "failure_messages.h"
#include "fx_config.h"
#include "generators.h"
#include "tail_bounds.h"

using fx::dsp::GatedHiss;
using fx::test::failAtFrame;
using fx::test::failWithLimit;

namespace {
constexpr size_t FRAMES_PER_SECOND = fx::audio::SAMPLE_RATE_HZ;
constexpr double SAMPLE_RATE_HZ = fx::audio::SAMPLE_RATE_HZ;
constexpr double MS_PER_SECOND = 1000.0;
constexpr size_t SILENT_SECONDS = 10;
constexpr float REPEAT_LEVEL = 0.1f;
constexpr size_t REPEAT_FRAMES = FRAMES_PER_SECOND / 10;
// After the release bound, the hiss must stay exactly 0 this long.
constexpr size_t STAYS_SILENT_FRAMES = FRAMES_PER_SECOND;
// The envelope's per-frame keep is a float and rounds each frame: it may run up to a frame ahead of the double model.
constexpr size_t MODEL_FRAMES_TOLERANCE = 1;
constexpr float LOUD_REPEAT = 0.8f;
constexpr double PEAK_TOLERANCE = 0.1;
constexpr float SINE_REPEAT_HZ = 220.0f;

// The release's share kept per frame, in double, from the configured time to within 1 %.
double releasePerFrame() {
    const double frames = static_cast<double>(fx::delay::HISS_GATE_RELEASE_MS) * SAMPLE_RATE_HZ / MS_PER_SECOND;
    return std::exp(-fx::test::LN_OF_ONE_HUNDRED / frames);
}

void testWithTheRepeatsExactlyZeroTheHissIsExactlyZero() {
    GatedHiss hiss(fx::delay::HISS_LEVEL, fx::delay::HISS_SEED);
    for (size_t n = 0; n < SILENT_SECONDS * FRAMES_PER_SECOND; ++n)
        TEST_ASSERT_TRUE_MESSAGE(hiss.next(0.0f) == 0.0f, "hiss without repeats");
}

// From 0.1 the envelope falls by the release per frame; it reaches EXACT_ZERO_BELOW after
// ln(0.1 / EXACT_ZERO_BELOW) / ln(100) release times (7 here), and is flushed to exact 0 one frame later.
void testAfterTheRepeatsStopTheHissFadesAndEndsInExactZeros() {
    GatedHiss hiss(fx::delay::HISS_LEVEL, fx::delay::HISS_SEED);
    for (size_t n = 0; n < REPEAT_FRAMES; ++n) hiss.next(REPEAT_LEVEL);
    const double floor = static_cast<double>(fx::audio::EXACT_ZERO_BELOW);
    const size_t zeroFrom = fx::test::gateReleaseFrames(static_cast<double>(REPEAT_LEVEL));
    double modelEnvelope = static_cast<double>(REPEAT_LEVEL);
    for (size_t frame = 0; frame < zeroFrom + STAYS_SILENT_FRAMES; ++frame) {
        modelEnvelope *= releasePerFrame();
        const float value = hiss.next(0.0f);
        const double aheadOfTheModel = modelEnvelope * std::pow(releasePerFrame(), MODEL_FRAMES_TOLERANCE);
        if (aheadOfTheModel > floor && value == 0.0f)
            failAtFrame("no hiss while the envelope is up", frame, modelEnvelope, floor);
        if (frame >= zeroFrom && value != 0.0f)
            failAtFrame("hiss after the release", frame, static_cast<double>(value), 0.0);
    }
}

double peakOverOneSecond(GatedHiss& hiss, const fx::test::Signal& repeats) {
    double peak = 0.0;
    for (size_t n = 0; n < repeats.size(); ++n) {
        const double value = std::fabs(static_cast<double>(hiss.next(repeats[n])));
        const double level = static_cast<double>(fx::delay::HISS_LEVEL);
        if (value > level) failAtFrame("hiss above its level", n, value, level);
        peak = std::max(peak, value);
    }
    return peak;
}

// Repeats held at the full envelope, held loud, and a loud sine (its peak at the full envelope and above).
std::vector<fx::test::Signal> repeatsAtTheFullEnvelopeOrAbove() {
    return {fx::test::Signal(FRAMES_PER_SECOND, fx::delay::HISS_GATE_FULL_ENVELOPE),
            fx::test::Signal(FRAMES_PER_SECOND, -LOUD_REPEAT),
            fx::test::sine(FRAMES_PER_SECOND, SINE_REPEAT_HZ, LOUD_REPEAT)};
}

void testUnderRepeatsAtTheFullEnvelopeOrAboveTheHissIsAtItsLevel() {
    for (const fx::test::Signal& repeats : repeatsAtTheFullEnvelopeOrAbove()) {
        GatedHiss hiss(fx::delay::HISS_LEVEL, fx::delay::HISS_SEED);
        const double peak = peakOverOneSecond(hiss, repeats);
        const double level = static_cast<double>(fx::delay::HISS_LEVEL);
        if (std::fabs(peak - level) > PEAK_TOLERANCE * level) failWithLimit("the hiss peak", peak, level);
    }
}

// A decay from full scale to exact 0: nowhere on the way does the hiss show a denormal envelope.
void testTheHissNeverShowsADenormal() {
    GatedHiss hiss(fx::delay::HISS_LEVEL, fx::delay::HISS_SEED);
    hiss.next(1.0f);
    for (size_t n = 0; n < SILENT_SECONDS * FRAMES_PER_SECOND; ++n) {
        const float value = hiss.next(0.0f);
        if (value != 0.0f && std::fabs(value) < std::numeric_limits<float>::min())
            failAtFrame("a denormal", n, static_cast<double>(value), 0.0);
    }
    TEST_ASSERT_TRUE_MESSAGE(hiss.next(0.0f) == 0.0f, "the hiss never ended");
}
}  // namespace

void runGatedHissTests() {
    RUN_TEST(testWithTheRepeatsExactlyZeroTheHissIsExactlyZero);
    RUN_TEST(testAfterTheRepeatsStopTheHissFadesAndEndsInExactZeros);
    RUN_TEST(testUnderRepeatsAtTheFullEnvelopeOrAboveTheHissIsAtItsLevel);
    RUN_TEST(testTheHissNeverShowsADenormal);
}
