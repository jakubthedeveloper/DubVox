#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <vector>

#include "audio_signal.h"
#include "dsp/delay_line.h"
#include "dsp/linear_interpolator.h"
#include "dsp/read_point.h"
#include "generators.h"

using fx::dsp::DelayLine;
using fx::dsp::LinearInterpolator;
using fx::dsp::ReadPoint;

namespace {
constexpr size_t LINE_FRAMES = 16;
constexpr float FRACTIONS[] = {0.25f, 0.5f, 0.75f};
// The straight line between two samples of at most 16 in magnitude: a few float roundings of that size.
constexpr float STRAIGHT_LINE_TOLERANCE = 1e-5f;

constexpr float SINE_HZ = 1000.0f;
constexpr float SINE_LEVEL = 0.5f;
constexpr size_t SINE_LINE_FRAMES = 64;
constexpr size_t SINE_FRAMES = 2000;
constexpr size_t SINE_FRAMES_BACK = 20;
constexpr double SINE_FRACTIONS[] = {0.1, 0.3, 0.5, 0.7, 0.9};
// Float rounding of the sine samples and of the interpolation, far below the interpolation error bound (1.3e-3).
constexpr double FLOAT_ROUNDING_TOLERANCE = 1e-6;

// The n-th sample written, all different and never 0.
float sampleNumber(size_t n) { return static_cast<float>(n + 1) * (n % 2 == 0 ? 1.0f : -1.0f); }

void testAtFractionZeroItIsExactlyTheOlderFrame() {
    std::vector<float> memory(LINE_FRAMES);
    DelayLine line(memory.data(), memory.size());
    for (size_t n = 0; n < LINE_FRAMES; ++n) line.write(sampleNumber(n));

    for (size_t back = 1; back < LINE_FRAMES; ++back)
        TEST_ASSERT_TRUE(LinearInterpolator::at(line, ReadPoint{back, 0.0f}) == line.readBeforeWrite(back));
}

void testInBetweenItIsTheStraightLineBetweenTheTwoFrames() {
    std::vector<float> memory(LINE_FRAMES);
    DelayLine line(memory.data(), memory.size());
    for (size_t n = 0; n < LINE_FRAMES; ++n) line.write(sampleNumber(n));

    for (size_t back = 2; back < LINE_FRAMES; ++back) {
        const float older = line.readBeforeWrite(back);
        const float newer = line.readBeforeWrite(back - 1);
        for (float fraction : FRACTIONS) {
            TEST_ASSERT_FLOAT_WITHIN(STRAIGHT_LINE_TOLERANCE, older + fraction * (newer - older),
                                     LinearInterpolator::at(line, ReadPoint{back, fraction}));
        }
    }
}

// The linear interpolation error of a function with |f''| <= M over a step h is at most M h^2 / 8 (e.g. Burden and
// Faires, Numerical Analysis, the interpolation error theorem for n = 1): for A sin(w n), w in radians per frame and
// h = 1, that is A w^2 / 8.
void testASineReadAtAFractionalDelayIsWithinTheLinearInterpolationErrorBound() {
    const double w = 2.0 * fx::test::PI * static_cast<double>(SINE_HZ) / fx::test::SAMPLE_RATE_HZ_DOUBLE;
    const double level = static_cast<double>(SINE_LEVEL);
    const double bound = level * w * w / 8.0 + FLOAT_ROUNDING_TOLERANCE;
    const fx::test::Signal input = fx::test::sine(SINE_FRAMES, SINE_HZ, SINE_LEVEL);
    for (double fraction : SINE_FRACTIONS) {
        std::vector<float> memory(SINE_LINE_FRAMES);
        DelayLine line(memory.data(), memory.size());
        double worst = 0.0;
        for (size_t n = 0; n < SINE_FRAMES; ++n) {
            const double delay = static_cast<double>(SINE_FRAMES_BACK) - fraction;
            const float read = LinearInterpolator::at(line, ReadPoint{SINE_FRAMES_BACK, static_cast<float>(fraction)});
            if (n >= SINE_FRAMES_BACK) {
                const double truth = level * std::sin(w * (static_cast<double>(n) - delay));
                worst = std::max(worst, std::fabs(static_cast<double>(read) - truth));
            }
            line.write(input[n]);
        }
        if (worst > bound) {
            char message[120];
            std::snprintf(message, sizeof message, "fraction %.1f: error %.3g, above the bound %.3g", fraction, worst,
                          bound);
            TEST_FAIL_MESSAGE(message);
        }
    }
}
}  // namespace

void runLinearInterpolatorTests() {
    RUN_TEST(testAtFractionZeroItIsExactlyTheOlderFrame);
    RUN_TEST(testInBetweenItIsTheStraightLineBetweenTheTwoFrames);
    RUN_TEST(testASineReadAtAFractionalDelayIsWithinTheLinearInterpolationErrorBound);
}
