#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "click_detector.h"
#include "dsp/delay_line.h"
#include "dsp/hermite_interpolator.h"
#include "dsp/linear_interpolator.h"
#include "dsp/read_point.h"
#include "failure_messages.h"
#include "generators.h"

using fx::dsp::DelayLine;
using fx::dsp::HermiteInterpolator;
using fx::dsp::LinearInterpolator;
using fx::dsp::ReadPoint;
using fx::test::Signal;
using fx::test::failWith;

namespace {
double asDouble(float value) { return static_cast<double>(value); }

constexpr size_t LINE_FRAMES = 16;
constexpr float NOISE_LEVEL = 1.0f;
constexpr uint32_t NOISE_SEED = 17;
constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
constexpr float FRACTIONS[] = {0.25f, 0.5f, 0.75f};
// A few float roundings of the cubic's terms, each at most a few times the line's peak of 1.
constexpr float ROUNDING_TOLERANCE = 1e-5f;

// A line of LINE_FRAMES frames, full of `samples` (the last one is the latest written).
struct Line {
    explicit Line(const Signal& samples) : memory(samples.size()), line(memory.data(), memory.size()) {
        for (float sample : samples) line.write(sample);
    }
    std::vector<float> memory;
    DelayLine line;
};

Signal noise() { return fx::test::whiteNoise(LINE_FRAMES, NOISE_LEVEL, NOISE_SEED); }

// ---- Criterion 1: at fraction 0 it is exactly the older frame and reads no other.

void testAtFractionZeroItIsExactlyTheOlderFrame() {
    const Line full(noise());
    for (size_t back = 1; back <= full.line.longestDelay(); ++back) {
        const float read = HermiteInterpolator::at(full.line, ReadPoint{back, 0.0f});
        if (!(read == full.line.readBeforeWrite(back)))
            failWith("%zu frames back: %.9g, the frame is %.9g", back, asDouble(read),
                     asDouble(full.line.readBeforeWrite(back)));
    }
}

// Every frame but the one read is NaN: a read of any neighbour would show.
void testAtFractionZeroItReadsNoOtherFrame() {
    constexpr float THE_FRAME = 0.25f;
    for (size_t back = 1; back < LINE_FRAMES; ++back) {
        Signal samples(LINE_FRAMES, NOT_A_NUMBER);
        samples[LINE_FRAMES - back] = THE_FRAME;
        const Line nanAround(samples);
        const float read = HermiteInterpolator::at(nanAround.line, ReadPoint{back, 0.0f});
        if (!(read == THE_FRAME)) failWith("%zu frames back between NaN: %.9g", back, asDouble(read));
    }
}

// ---- Criterion 2: fraction 1 at n is fraction 0 at n - 1: continuous across frame boundaries.

void testAtFractionOneItIsTheNewerFrame() {
    const Line full(noise());
    for (size_t back = 2; back <= full.line.longestDelay(); ++back) {
        const float atOne = HermiteInterpolator::at(full.line, ReadPoint{back, 1.0f});
        const float newerAtZero = HermiteInterpolator::at(full.line, ReadPoint{back - 1, 0.0f});
        if (std::fabs(atOne - newerAtZero) > ROUNDING_TOLERANCE)
            failWith("%zu frames back at fraction 1: %.9g, one frame newer at 0: %.9g", back, asDouble(atOne),
                     asDouble(newerAtZero));
    }
}

// ---- Criterion 3: a constant and a straight line come out exactly, at every fraction.

constexpr float CONSTANT_LEVEL = 0.5f;
constexpr float SLOPE_PER_FRAME = 0.01f;
constexpr float LINE_OFFSET = -0.08f;
constexpr size_t FRACTION_STEPS = 32;
// Values below 1: a few float roundings of terms of that size.
constexpr double EXACT_TOLERANCE = 1e-6;

// Frames back whose four frames are all written and none is edge-held: 3 up to the longest delay less the older tap.
void assertReproduced(const Signal& samples, double (*valueAt)(double position)) {
    const Line line(samples);
    for (size_t back = 3; back < line.line.longestDelay(); ++back) {
        for (size_t step = 0; step <= FRACTION_STEPS; ++step) {
            const double fraction = static_cast<double>(step) / static_cast<double>(FRACTION_STEPS);
            const double position = static_cast<double>(LINE_FRAMES - back) + fraction;
            const float read = HermiteInterpolator::at(line.line, ReadPoint{back, static_cast<float>(fraction)});
            if (std::fabs(asDouble(read) - valueAt(position)) > EXACT_TOLERANCE)
                failWith("%zu frames back at fraction %.4f: %.9g, the signal is %.9g there", back, fraction,
                         asDouble(read), valueAt(position));
        }
    }
}

double constantAt(double) { return asDouble(CONSTANT_LEVEL); }
double straightLineAt(double position) { return asDouble(SLOPE_PER_FRAME) * position + asDouble(LINE_OFFSET); }

void testAConstantIsReproducedAtEveryFraction() {
    assertReproduced(Signal(LINE_FRAMES, CONSTANT_LEVEL), constantAt);
}

void testAStraightLineIsReproducedAtEveryFraction() {
    assertReproduced(fx::test::ramp(LINE_FRAMES, LINE_OFFSET, SLOPE_PER_FRAME), straightLineAt);
}

// ---- Criterion 4: a sine at fractional delays, within the cubic error bound and far below the linear error.

constexpr float SINE_HZ = 1000.0f;
constexpr float SINE_LEVEL = 0.5f;
constexpr size_t SINE_LINE_FRAMES = 64;
constexpr size_t SINE_FRAMES = 2000;
constexpr size_t SINE_FRAMES_BACK = 20;
constexpr double SINE_FRACTIONS[] = {0.1, 0.3, 0.5, 0.7, 0.9};
// Float rounding of the sine samples and of the interpolation, far below the cubic error bound (6.1e-5).
constexpr double FLOAT_ROUNDING_TOLERANCE = 1e-6;
// Theory: the linear error over the Hermite error is 26 at 0.1 and 0.9, 52 at 0.3 and 0.7, 263 at 0.5.
constexpr double LEAST_ERROR_RATIO = 20.0;
constexpr double CUBIC_SLOPE_TERM = 24.0;
constexpr double CUBIC_CURVE_TERM = 384.0;

double radiansPerFrame(float hz) { return 2.0 * fx::test::PI * asDouble(hz) / fx::test::SAMPLE_RATE_HZ_DOUBLE; }

// The 4-point cubic Hermite (Catmull-Rom) error for A sin(w n): the cubic interpolation error f''''/384 and the
// central-difference slope error f'''/6 times the largest slope weight t (1 - t) <= 1/4.
double hermiteErrorBound(double level, double w) {
    return level * (w * w * w / CUBIC_SLOPE_TERM + w * w * w * w / CUBIC_CURVE_TERM);
}

// The linear interpolation error M h^2 / 8 for |f''| <= M (Burden and Faires, the interpolation error theorem).
double linearErrorBound(double level, double w) { return level * w * w / 8.0; }

// The largest error of a sine read at a fixed fractional delay, against the exact sine in double.
template <typename Interpolator>
double worstSineError(double fraction) {
    const double w = radiansPerFrame(SINE_HZ);
    const Signal input = fx::test::sine(SINE_FRAMES, SINE_HZ, SINE_LEVEL);
    std::vector<float> memory(SINE_LINE_FRAMES);
    DelayLine line(memory.data(), memory.size());
    const double delay = static_cast<double>(SINE_FRAMES_BACK) - fraction;
    double worst = 0.0;
    for (size_t n = 0; n < SINE_FRAMES; ++n) {
        const float read = Interpolator::at(line, ReadPoint{SINE_FRAMES_BACK, static_cast<float>(fraction)});
        if (n > SINE_FRAMES_BACK + Interpolator::OLDER_TAPS) {
            const double truth = asDouble(SINE_LEVEL) * std::sin(w * (static_cast<double>(n) - delay));
            worst = std::max(worst, std::fabs(asDouble(read) - truth));
        }
        line.write(input[n]);
    }
    return worst;
}

void testASineReadAtAFractionalDelayIsWithinTheCubicErrorBoundAndFarBelowTheLinearError() {
    const double bound = hermiteErrorBound(asDouble(SINE_LEVEL), radiansPerFrame(SINE_HZ)) + FLOAT_ROUNDING_TOLERANCE;
    for (double fraction : SINE_FRACTIONS) {
        const double hermite = worstSineError<HermiteInterpolator>(fraction);
        const double linear = worstSineError<LinearInterpolator>(fraction);
        if (hermite > bound) failWith("fraction %.1f: error %.3g, above the bound %.3g", fraction, hermite, bound);
        if (!(linear >= LEAST_ERROR_RATIO * hermite))
            failWith("fraction %.1f: the linear error %.3g is not %.0f times the Hermite error %.3g", fraction, linear,
                     LEAST_ERROR_RATIO, hermite);
    }
}

// ---- Criterion 5: near the top of the band the Hermite read keeps most of the amplitude, the linear one less.

constexpr float TOP_SINE_HZ = 10000.0f;
constexpr float TOP_SINE_SECONDS = 0.5f;
constexpr float HALF_A_FRAME = 0.5f;
// Theory (9 cos(w/2) - cos(3w/2)) / 8 = 0.918 at 10 kHz.
constexpr double LEAST_HERMITE_GAIN = 0.91;
constexpr double UNITY_GAIN = 1.0;
// The Hann-windowed amplitude of a steady sine against cos(pi f / fs): window leakage and float rounding.
constexpr double LINEAR_GAIN_TOLERANCE = 1e-3;

template <typename Interpolator>
double gainAtHalfAFrame(float hz) {
    const Signal input = fx::test::sine(fx::test::framesFor(TOP_SINE_SECONDS), hz, SINE_LEVEL);
    std::vector<float> memory(SINE_LINE_FRAMES);
    DelayLine line(memory.data(), memory.size());
    Signal output;
    for (size_t n = 0; n < input.size(); ++n) {
        const float read = Interpolator::at(line, ReadPoint{SINE_FRAMES_BACK, HALF_A_FRAME});
        if (n >= SINE_LINE_FRAMES) output.push_back(read);
        line.write(input[n]);
    }
    return asDouble(fx::test::amplitudeAt(output, hz)) / asDouble(SINE_LEVEL);
}

void testNearTheTopOfTheBandTheHermiteReadKeepsMoreThanTheLinearOne() {
    const double hermite = gainAtHalfAFrame<HermiteInterpolator>(TOP_SINE_HZ);
    const double linear = gainAtHalfAFrame<LinearInterpolator>(TOP_SINE_HZ);
    const double linearTheory = std::cos(fx::test::PI * asDouble(TOP_SINE_HZ) / fx::test::SAMPLE_RATE_HZ_DOUBLE);
    if (!(hermite >= LEAST_HERMITE_GAIN && hermite <= UNITY_GAIN))
        failWith("the Hermite read keeps %.4f of a 10 kHz sine at fraction 0.5, at least %.2f and at most 1", hermite,
                 LEAST_HERMITE_GAIN);
    if (std::fabs(linear - linearTheory) > LINEAR_GAIN_TOLERANCE)
        failWith("the linear read keeps %.4f of a 10 kHz sine at fraction 0.5, cos(pi f / fs) is %.4f", linear,
                 linearTheory);
}

// ---- Criterion 6: no zipper noise while the read point moves through many fractions and frame boundaries.

constexpr size_t MOVING_LINE_FRAMES = 4096;
constexpr double MOVING_START_DELAY_FRAMES = 3000.0;
constexpr double MOVING_FRAMES_PER_FRAME = 1.03;
constexpr float MOVING_SECONDS = 2.0f;
constexpr float MOVING_LEVEL = 1.0f;
// The click detector's rule: the highest tone times the pitch ratio of the moving read times CLICK_FMAX_PER_TONE.
constexpr double MOVING_CLICK_FMAX_HZ =
    static_cast<double>(SINE_HZ) * MOVING_FRAMES_PER_FRAME * static_cast<double>(fx::test::CLICK_FMAX_PER_TONE);

struct MovingRead {
    Signal output;
    double worstError;
};

// The delay shrinks by 0.03 frames per frame from 3000: the read point advances 1.03 frames per frame. The read
// point's exact sine, in double, from the first frame whose four frames are all on the line.
template <typename Interpolator>
MovingRead movingRead() {
    const double w = radiansPerFrame(SINE_HZ);
    const Signal input = fx::test::sine(fx::test::framesFor(MOVING_SECONDS), SINE_HZ, MOVING_LEVEL);
    std::vector<float> memory(MOVING_LINE_FRAMES);
    DelayLine line(memory.data(), memory.size());
    MovingRead result{{}, 0.0};
    for (size_t n = 0; n < input.size(); ++n) {
        const double delay =
            MOVING_START_DELAY_FRAMES - (MOVING_FRAMES_PER_FRAME - 1.0) * static_cast<double>(n);
        const double framesBack = std::ceil(delay);
        const float read = Interpolator::at(
            line, ReadPoint{static_cast<size_t>(framesBack), static_cast<float>(framesBack - delay)});
        if (n >= MOVING_LINE_FRAMES) {
            result.output.push_back(read);
            const double truth = asDouble(MOVING_LEVEL) * std::sin(w * (static_cast<double>(n) - delay));
            result.worstError = std::max(result.worstError, std::fabs(asDouble(read) - truth));
        }
        line.write(input[n]);
    }
    return result;
}

template <typename Interpolator>
void assertMovingReadIsCleanWithin(double bound, const char* name) {
    const MovingRead read = movingRead<Interpolator>();
    const fx::test::ClickReport clicks =
        fx::test::detectClicks(read.output, static_cast<float>(MOVING_CLICK_FMAX_HZ));
    if (clicks.found)
        failWith("%s: a click at frame %zu, ratio %.2f", name, clicks.firstFrame, asDouble(clicks.worstRatio));
    if (read.worstError > bound)
        failWith("%s: error %.3g against the moving read point's sine, bound %.3g", name, read.worstError, bound);
}

void testAMovingReadPointMakesNoZipperNoise() {
    const double w = radiansPerFrame(SINE_HZ);
    const double level = asDouble(MOVING_LEVEL);
    assertMovingReadIsCleanWithin<HermiteInterpolator>(hermiteErrorBound(level, w) + FLOAT_ROUNDING_TOLERANCE,
                                                        "Hermite");
    assertMovingReadIsCleanWithin<LinearInterpolator>(linearErrorBound(level, w) + FLOAT_ROUNDING_TOLERANCE,
                                                       "linear");
}

// ---- Criterion 7: near the start of the line the missing newer taps are the latest written frame; no wrap.

// |out - b| <= (2/27) |b - a| at framesBack 1: the largest t (1 - t)^2 / 2 is 2/27, at t = 1/3.
constexpr double EDGE_OVERSHOOT_SHARE = 2.0 / 27.0;
constexpr float MARKER = 1e9f;
constexpr size_t MARKED_OLDEST_FRAMES = 3;
// The sum of the absolute Hermite weights, 1 + t (1 - t), is at most 1.25: a read of noise of peak 1 stays below it.
constexpr double LARGEST_WEIGHT_SUM = 1.25;

// The Catmull-Rom formula of the brief, in double.
double catmullRom(double a, double b, double c, double d, double t) {
    return b + 0.5 * t * ((c - a) + t * ((2.0 * a - 5.0 * b + 4.0 * c - d) + t * (3.0 * (b - c) + d - a)));
}

void testNearTheStartTheMissingNewerTapsAreTheLatestFrame() {
    const Line full(noise());
    const DelayLine& line = full.line;
    const double latest = asDouble(line.readBeforeWrite(1));
    for (size_t back : {size_t{1}, size_t{2}}) {
        const double a = asDouble(line.readBeforeWrite(back + 1));
        const double b = asDouble(line.readBeforeWrite(back));
        const double c = back >= 2 ? asDouble(line.readBeforeWrite(back - 1)) : latest;
        const double d = latest;
        for (float fraction : FRACTIONS) {
            const double read = asDouble(HermiteInterpolator::at(line, ReadPoint{back, fraction}));
            const double expected = catmullRom(a, b, c, d, asDouble(fraction));
            if (std::fabs(read - expected) > asDouble(ROUNDING_TOLERANCE))
                failWith("%zu frames back at fraction %.2f: %.9g, the formula with the latest frame gives %.9g",
                         back, asDouble(fraction), read, expected);
            const double edgeBound = EDGE_OVERSHOOT_SHARE * std::fabs(b - a) + asDouble(ROUNDING_TOLERANCE);
            if (back == 1 && std::fabs(read - b) > edgeBound)
                failWith("1 frame back at fraction %.2f: %.9g is further than 2/27 |b - a| from b = %.9g",
                         asDouble(fraction), read, b);
        }
    }
}

// The oldest frames hold a marker: a newer tap index that wrapped below 0 would be kept at the longest delay and
// read one of them.
void testNearTheStartNoNewerTapWrapsToTheOldestFrames() {
    Signal samples = noise();
    std::fill(samples.begin(), samples.begin() + MARKED_OLDEST_FRAMES, MARKER);
    const Line marked(samples);
    for (size_t back : {size_t{1}, size_t{2}}) {
        for (float fraction : FRACTIONS) {
            const float read = HermiteInterpolator::at(marked.line, ReadPoint{back, fraction});
            if (!(std::fabs(asDouble(read)) <= LARGEST_WEIGHT_SUM * asDouble(NOISE_LEVEL)))
                failWith("%zu frames back at fraction %.2f: %.9g, the oldest frames were read", back,
                         asDouble(fraction), asDouble(read));
        }
    }
}

// ---- Criterion 8: the taps it states are the frames it reads.

void testItReadsExactlyTheFramesItsTapsState() {
    constexpr float HALF = 0.5f;
    const long older = static_cast<long>(HermiteInterpolator::OLDER_TAPS);
    const long newer = static_cast<long>(HermiteInterpolator::NEWER_TAPS);
    for (size_t nanBack = 1; nanBack < LINE_FRAMES; ++nanBack) {
        Signal samples = noise();
        samples[LINE_FRAMES - nanBack] = NOT_A_NUMBER;
        const Line line(samples);
        for (size_t back = 1; back <= line.line.longestDelay(); ++back) {
            const long n = static_cast<long>(back);
            const long k = static_cast<long>(nanBack);
            const bool read = k <= n + older && k >= n - 1 - newer;
            const bool isNan = std::isnan(HermiteInterpolator::at(line.line, ReadPoint{back, HALF}));
            if (isNan != read)
                failWith("NaN %zu frames back, read at %zu frames back: %s", nanBack, back,
                         isNan ? "NaN, though it is not one of the frames the taps state" : "the NaN frame not read");
        }
    }
}
}  // namespace

void runHermiteInterpolatorTests() {
    RUN_TEST(testAtFractionZeroItIsExactlyTheOlderFrame);
    RUN_TEST(testAtFractionZeroItReadsNoOtherFrame);
    RUN_TEST(testAtFractionOneItIsTheNewerFrame);
    RUN_TEST(testAConstantIsReproducedAtEveryFraction);
    RUN_TEST(testAStraightLineIsReproducedAtEveryFraction);
    RUN_TEST(testASineReadAtAFractionalDelayIsWithinTheCubicErrorBoundAndFarBelowTheLinearError);
    RUN_TEST(testNearTheTopOfTheBandTheHermiteReadKeepsMoreThanTheLinearOne);
    RUN_TEST(testAMovingReadPointMakesNoZipperNoise);
    RUN_TEST(testNearTheStartTheMissingNewerTapsAreTheLatestFrame);
    RUN_TEST(testNearTheStartNoNewerTapWrapsToTheOldestFrames);
    RUN_TEST(testItReadsExactlyTheFramesItsTapsState);
}
