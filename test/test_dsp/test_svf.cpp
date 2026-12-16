#include <unity.h>

#include <algorithm>
#include <cfenv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "click_detector.h"
#include "dsp/svf.h"
#include "failure_messages.h"
#include "fx_config.h"
#include "generators.h"
#include "tail_bounds.h"

using fx::dsp::Svf;
using fx::test::Signal;
using fx::test::failWith;

namespace {
double asDouble(float value) { return static_cast<double>(value); }

constexpr float SAMPLE_RATE_HZ = static_cast<float>(fx::audio::SAMPLE_RATE_HZ);
constexpr float HIGHEST_CORNER_HZ = fx::audio::HIGHEST_CORNER_PER_SAMPLE_RATE * SAMPLE_RATE_HZ;
constexpr float CORNERS_HZ[] = {200.0f, 1000.0f, 5000.0f};
// At 5 kHz the bilinear transform's zero at fs / 2 steepens the low-pass and a decade above is past Nyquist: the
// slopes are checked on the two lower corners (the analytic match covers 5 kHz).
constexpr float SLOPE_CORNERS_HZ[] = {200.0f, 1000.0f};
constexpr float RESPONSE_HZ[] = {20.0f,   50.0f,   100.0f,  200.0f,   500.0f,   1000.0f,
                                 2000.0f, 4000.0f, 8000.0f, 12000.0f, 15000.0f, 18000.0f};
constexpr float SINE_LEVEL = 0.5f;
// Many time constants of the lowest corner (1.1 ms at 200 Hz), then a window of 20 periods of the lowest tone.
constexpr float SETTLE_SECONDS = 0.5f;
constexpr float MEASURE_SECONDS = 1.0f;

constexpr double CORNER_GAIN_DB = -3.0103;
// The prewarped bilinear corner is exact; what is left is the window of the measurement and float rounding.
constexpr double CORNER_GAIN_TOLERANCE_DB = 0.05;
constexpr double DECADE = 10.0;
constexpr double OCTAVE = 2.0;
constexpr double PASS_BAND_TOLERANCE_DB = 0.1;
constexpr double ONE_OCTAVE_DB = -12.0;
constexpr double ONE_OCTAVE_TOLERANCE_DB = 1.0;
constexpr double TWO_OCTAVES_DB = -24.0;
constexpr double TWO_OCTAVES_TOLERANCE_DB = 1.5;

// The analytic response by depth: float rounding of the states sets a floor far below the signal, so the deeper the
// gain the wider the tolerance, and below -80 dB only "deep enough" is asked.
constexpr double CLOSE_DEPTH_DB = -40.0;
constexpr double CLOSE_TOLERANCE_DB = 0.05;
constexpr double DEEP_DEPTH_DB = -80.0;
constexpr double DEEP_TOLERANCE_DB = 0.5;
constexpr double DEEPEST_MEASURED_DB = -75.0;

// The Hann-windowed measurement of a pass-band sine reads up to a few thousandths of a dB above its true gain of 1.
constexpr double GAIN_MEASURING_TOLERANCE_DB = 0.01;

enum class Output { Lowpass, Highpass };
constexpr Output OUTPUTS[] = {Output::Lowpass, Output::Highpass};
const char* nameOf(Output output) { return output == Output::Lowpass ? "low-pass" : "high-pass"; }

struct Outputs {
    Signal lowpass;
    Signal highpass;
    const Signal& of(Output output) const { return output == Output::Lowpass ? lowpass : highpass; }
};

// Both outputs, one process call per sample; `cornerAtBlock` (when given) sets the corner before every block.
template <typename CornerAtBlock>
Outputs throughSvf(Svf& svf, const Signal& input, CornerAtBlock cornerAtBlock) {
    Outputs outputs;
    outputs.lowpass.reserve(input.size());
    outputs.highpass.reserve(input.size());
    for (size_t n = 0; n < input.size(); ++n) {
        if (n % fx::audio::BLOCK_FRAMES == 0) cornerAtBlock(svf, n / fx::audio::BLOCK_FRAMES);
        svf.process(input[n]);
        outputs.lowpass.push_back(svf.lowpass());
        outputs.highpass.push_back(svf.highpass());
    }
    return outputs;
}

Outputs throughSvf(Svf& svf, const Signal& input) {
    return throughSvf(svf, input, [](Svf&, size_t) {});
}

Outputs throughSvfAt(float cornerHz, const Signal& input) {
    Svf svf;
    svf.setCornerHz(cornerHz);
    return throughSvf(svf, input);
}

struct Gains {
    double lowpassDb;
    double highpassDb;
    double of(Output output) const { return output == Output::Lowpass ? lowpassDb : highpassDb; }
};

// The gain of a settled sine at `hz` through a filter at `cornerHz`, both outputs.
Gains gainsAt(float cornerHz, float hz) {
    const Signal input = fx::test::sine(fx::test::framesFor(SETTLE_SECONDS + MEASURE_SECONDS), hz, SINE_LEVEL);
    const Outputs outputs = throughSvfAt(cornerHz, input);
    const size_t from = fx::test::framesFor(SETTLE_SECONDS);
    const size_t frames = fx::test::framesFor(MEASURE_SECONDS);
    const Signal settledInput = fx::test::slice(input, from, frames);
    return {asDouble(fx::test::gainDbAt(settledInput, fx::test::slice(outputs.lowpass, from, frames), hz)),
            asDouble(fx::test::gainDbAt(settledInput, fx::test::slice(outputs.highpass, from, frames), hz))};
}

void assertGainWithin(Output output, float cornerHz, double hz, double expectedDb, double toleranceDb) {
    const double measured = gainsAt(cornerHz, static_cast<float>(hz)).of(output);
    if (std::fabs(measured - expectedDb) > toleranceDb)
        failWith("%s at %.0f Hz: %.3f dB at %.1f Hz, expected %.3f +- %.2f dB", nameOf(output), asDouble(cornerHz),
                 measured, hz, expectedDb, toleranceDb);
}

// ---- Criterion 9: -3 dB at the corner, flat in the pass band, 12 dB per octave in the stop band.

void testBothOutputsAreMinusThreeDecibelsAtTheCorner() {
    for (float corner : CORNERS_HZ) {
        for (Output output : OUTPUTS)
            assertGainWithin(output, corner, asDouble(corner), CORNER_GAIN_DB, CORNER_GAIN_TOLERANCE_DB);
    }
}

void testTheLowpassIsFlatADecadeBelowItsCornerAndFallsTwelveDecibelsPerOctaveAboveIt() {
    for (float corner : SLOPE_CORNERS_HZ) {
        const double hz = asDouble(corner);
        assertGainWithin(Output::Lowpass, corner, hz / DECADE, 0.0, PASS_BAND_TOLERANCE_DB);
        assertGainWithin(Output::Lowpass, corner, hz * OCTAVE, ONE_OCTAVE_DB, ONE_OCTAVE_TOLERANCE_DB);
        assertGainWithin(Output::Lowpass, corner, hz * OCTAVE * OCTAVE, TWO_OCTAVES_DB, TWO_OCTAVES_TOLERANCE_DB);
    }
}

void testTheHighpassIsFlatADecadeAboveItsCornerAndFallsTwelveDecibelsPerOctaveBelowIt() {
    for (float corner : SLOPE_CORNERS_HZ) {
        const double hz = asDouble(corner);
        assertGainWithin(Output::Highpass, corner, hz * DECADE, 0.0, PASS_BAND_TOLERANCE_DB);
        assertGainWithin(Output::Highpass, corner, hz / OCTAVE, ONE_OCTAVE_DB, ONE_OCTAVE_TOLERANCE_DB);
        assertGainWithin(Output::Highpass, corner, hz / (OCTAVE * OCTAVE), TWO_OCTAVES_DB, TWO_OCTAVES_TOLERANCE_DB);
    }
}

// ---- Criterion 10: both outputs are the prewarped bilinear Butterworth of the design formula.

constexpr double DB_PER_GAIN_DECADE = 20.0;

double prewarped(double hz) { return std::tan(fx::test::PI * hz / fx::test::SAMPLE_RATE_HZ_DOUBLE); }

// The analog second-order Butterworth, |H_LP| = 1 / sqrt(1 + r^4) and |H_HP| = r^2 |H_LP|, at the prewarped ratio
// r = tan(pi f / fs) / tan(pi fc / fs): the bilinear transform maps the analog response onto that axis.
double analyticGainDb(Output output, double hz, double cornerHz) {
    const double r = prewarped(hz) / prewarped(cornerHz);
    const double lowpass = 1.0 / std::sqrt(1.0 + r * r * r * r);
    return DB_PER_GAIN_DECADE * std::log10(output == Output::Lowpass ? lowpass : r * r * lowpass);
}

void assertMatchesTheAnalyticResponse(Output output, float cornerHz, float hz, double measuredDb) {
    const double expected = analyticGainDb(output, asDouble(hz), asDouble(cornerHz));
    if (expected > DEEP_DEPTH_DB) {
        const double tolerance = expected > CLOSE_DEPTH_DB ? CLOSE_TOLERANCE_DB : DEEP_TOLERANCE_DB;
        if (std::fabs(measuredDb - expected) > tolerance)
            failWith("%s at %.0f Hz: %.3f dB at %.0f Hz, the design gives %.3f +- %.2f dB", nameOf(output),
                     asDouble(cornerHz), measuredDb, asDouble(hz), expected, tolerance);
    } else if (!(measuredDb < DEEPEST_MEASURED_DB)) {
        failWith("%s at %.0f Hz: %.3f dB at %.0f Hz, the design gives %.1f dB, so below %.0f dB", nameOf(output),
                 asDouble(cornerHz), measuredDb, asDouble(hz), expected, DEEPEST_MEASURED_DB);
    }
}

void testBothOutputsMatchTheBilinearButterworthResponse() {
    for (float corner : CORNERS_HZ) {
        std::vector<float> frequencies(std::begin(RESPONSE_HZ), std::end(RESPONSE_HZ));
        frequencies.push_back(corner);
        for (float hz : frequencies) {
            const Gains gains = gainsAt(corner, hz);
            for (Output output : OUTPUTS) assertMatchesTheAnalyticResponse(output, corner, hz, gains.of(output));
        }
    }
}

// ---- Criterion 11: the filter only cuts.

void testNeitherOutputHasAGainAboveOne() {
    for (float corner : CORNERS_HZ) {
        for (float hz : RESPONSE_HZ) {
            const Gains gains = gainsAt(corner, hz);
            for (Output output : OUTPUTS) {
                if (gains.of(output) > GAIN_MEASURING_TOLERANCE_DB)
                    failWith("%s at %.0f Hz: %.4f dB at %.0f Hz, above unity", nameOf(output), asDouble(corner),
                             gains.of(output), asDouble(hz));
            }
        }
    }
}

// The bilinear Butterworth biquad (RBJ's Audio EQ Cookbook with Q = 1 / sqrt(2), the same prewarped K), in direct
// form and double: an independent route to the impulse response of each output.
constexpr double SQRT_TWO = 1.41421356237309504880;
constexpr float IMPULSE_RESPONSE_SECONDS = 3.0f;

std::vector<double> impulseResponse(Output output, double cornerHz) {
    const double k = prewarped(cornerHz);
    const double norm = 1.0 / (1.0 + SQRT_TWO * k + k * k);
    const double b0 = output == Output::Lowpass ? k * k * norm : norm;
    const double b1 = output == Output::Lowpass ? 2.0 * b0 : -2.0 * b0;
    const double b2 = b0;
    const double a1 = 2.0 * (k * k - 1.0) * norm;
    const double a2 = (1.0 - SQRT_TWO * k + k * k) * norm;
    std::vector<double> response(fx::test::framesFor(IMPULSE_RESPONSE_SECONDS));
    double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
    for (size_t n = 0; n < response.size(); ++n) {
        const double x = n == 0 ? 1.0 : 0.0;
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        response[n] = y;
    }
    return response;
}

// The most an output can raise a peak: the sum of the absolute impulse response.
double absoluteSum(Output output, double cornerHz) {
    double sum = 0.0;
    for (double sample : impulseResponse(output, cornerHz)) sum += std::fabs(sample);
    return sum;
}

constexpr float NOISE_SECONDS = 1.0f;
constexpr float NOISE_LEVEL = 1.0f;
constexpr uint32_t NOISE_SEED = 29;
// Float rounding of the output against the double bound.
constexpr double PEAK_TOLERANCE = 1e-5;
constexpr float LOWEST_CORNER_HZ = 20.0f;
constexpr float PEAK_CORNERS_HZ[] = {LOWEST_CORNER_HZ, 200.0f, 1000.0f, 5000.0f, HIGHEST_CORNER_HZ};

void testForNoiseNeitherOutputPeaksAboveItsAbsoluteImpulseResponseSum() {
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), NOISE_LEVEL, NOISE_SEED);
    const double inputPeak = asDouble(fx::test::peak(noise));
    for (float corner : PEAK_CORNERS_HZ) {
        const Outputs outputs = throughSvfAt(corner, noise);
        for (Output output : OUTPUTS) {
            const double bound = inputPeak * absoluteSum(output, asDouble(corner)) + PEAK_TOLERANCE;
            const double measured = asDouble(fx::test::peak(outputs.of(output)));
            if (!(measured <= bound))
                failWith("%s at %.0f Hz: a noise peak of %.5f, the bound %.5f", nameOf(output), asDouble(corner),
                         measured, bound);
        }
    }
}

// ---- Criterion 12: a moving corner keeps the filter stable and quiet.

constexpr float TONE_HZ = 1000.0f;
constexpr float MOVING_SECONDS = 2.0f;
constexpr float RANDOM_LOWEST_HZ = 100.0f;
constexpr float RANDOM_HIGHEST_HZ = 10000.0f;
constexpr uint32_t CORNER_SEED = 31;

// Log-uniform corners from uniform noise in [-1, 1), one per block.
float randomCorner(float uniform) {
    const float share = 0.5f * (uniform + 1.0f);
    return RANDOM_LOWEST_HZ * std::pow(RANDOM_HIGHEST_HZ / RANDOM_LOWEST_HZ, share);
}

void testACornerJumpingEveryBlockStaysFiniteAndBounded() {
    const Signal input = fx::test::sine(fx::test::framesFor(MOVING_SECONDS), TONE_HZ, SINE_LEVEL);
    const Signal uniform =
        fx::test::whiteNoise(input.size() / fx::audio::BLOCK_FRAMES + 1, NOISE_LEVEL, CORNER_SEED);
    Svf svf;
    const auto cornerAt = [&uniform](Svf& filter, size_t block) { filter.setCornerHz(randomCorner(uniform[block])); };
    const Outputs outputs = throughSvf(svf, input, cornerAt);
    // What a fixed corner in the range could give any input of this peak: the high-pass's absolute impulse response
    // sum is largest at the lowest corner (2.42 at 100 Hz), the low-pass's at the highest. A jump leaves the states
    // where they were, so a time-varying filter has no such proof; measured: 0.552 (low-pass) and 0.919 (high-pass)
    // on the sine of 0.5, against 1.21.
    const double bound = asDouble(SINE_LEVEL) * std::max(absoluteSum(Output::Highpass, asDouble(RANDOM_LOWEST_HZ)),
                                                         absoluteSum(Output::Lowpass, asDouble(RANDOM_HIGHEST_HZ)));
    for (Output output : OUTPUTS) {
        TEST_ASSERT_FALSE_MESSAGE(fx::test::containsNanOrInf(outputs.of(output)), nameOf(output));
        const double measured = asDouble(fx::test::peak(outputs.of(output)));
        if (!(measured <= bound))
            failWith("%s: a peak of %.4f with the corner jumping every block, the bound %.4f", nameOf(output),
                     measured, bound);
    }
}

constexpr float SWEEP_FROM_HZ = 500.0f;
constexpr float SWEEP_OCTAVES = 2.0f;
constexpr float SWEEP_SECONDS = 1.0f;
constexpr float SWEEP_SETTLE_SECONDS = 0.2f;
// The click detector's rule: the tone times CLICK_FMAX_PER_TONE (a filter does not change the pitch).
constexpr float SWEEP_CLICK_FMAX_HZ = TONE_HZ * fx::test::CLICK_FMAX_PER_TONE;

// Up two octaves across the tone, once per block on an exponential curve; the analysis starts with the sweep.
void testACornerSweptSmoothlyAcrossTwoOctavesMakesNoClick() {
    const size_t settle = fx::test::framesFor(SWEEP_SETTLE_SECONDS);
    const size_t sweep = fx::test::framesFor(SWEEP_SECONDS);
    const Signal input = fx::test::sine(settle + sweep, TONE_HZ, SINE_LEVEL);
    const auto cornerAt = [settle, sweep](Svf& filter, size_t block) {
        const size_t frame = block * fx::audio::BLOCK_FRAMES;
        const float share =
            frame < settle ? 0.0f : static_cast<float>(frame - settle) / static_cast<float>(sweep);
        filter.setCornerHz(SWEEP_FROM_HZ * std::pow(2.0f, SWEEP_OCTAVES * share));
    };
    Svf svf;
    const Outputs outputs = throughSvf(svf, input, cornerAt);
    for (Output output : OUTPUTS) {
        const fx::test::ClickReport clicks =
            fx::test::detectClicks(fx::test::slice(outputs.of(output), settle, sweep), SWEEP_CLICK_FMAX_HZ);
        if (clicks.found)
            failWith("%s: a click %zu frames into the sweep, ratio %.2f", nameOf(output), clicks.firstFrame,
                     asDouble(clicks.worstRatio));
    }
}

// ---- Criterion 13: corners outside the range stay finite and bounded.

void testACornerOutsideTheRangeStaysFiniteAndBounded() {
    const float infinity = std::numeric_limits<float>::infinity();
    const float corners[] = {0.5f * SAMPLE_RATE_HZ, 0.75f * SAMPLE_RATE_HZ, SAMPLE_RATE_HZ, infinity, 0.0f,
                             -RANDOM_LOWEST_HZ,     -infinity,              std::numeric_limits<float>::quiet_NaN()};
    // Kept at the highest corner or at 0 Hz (the low-pass holds 0, the high-pass passes the input): bounded by the
    // larger absolute impulse response sum at the highest corner, or 1.
    const double largestSum = std::max({absoluteSum(Output::Lowpass, asDouble(HIGHEST_CORNER_HZ)),
                                        absoluteSum(Output::Highpass, asDouble(HIGHEST_CORNER_HZ)), 1.0});
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), NOISE_LEVEL, NOISE_SEED);
    const double bound = largestSum * asDouble(fx::test::peak(noise)) + PEAK_TOLERANCE;
    for (float corner : corners) {
        const Outputs outputs = throughSvfAt(corner, noise);
        for (Output output : OUTPUTS) {
            const Signal& signal = outputs.of(output);
            if (fx::test::containsNanOrInf(signal))
                failWith("%s at %g Hz: NaN or infinity", nameOf(output), asDouble(corner));
            if (!(asDouble(fx::test::peak(signal)) <= bound))
                failWith("%s at %g Hz: a peak of %.4f, the bound %.4f", nameOf(output), asDouble(corner),
                         asDouble(fx::test::peak(signal)), bound);
        }
    }
}

// ---- Criterion 14: after noise both outputs end in exact zeros, and the filter is as new.

constexpr float TAIL_NOISE_SECONDS = 0.1f;
constexpr float TAIL_SECONDS = 10.0f;
constexpr size_t IMPULSE_RESPONSE_FRAMES = 2000;

// The two states of the design formula, in double, for an impulse: v3 = x - ic2, v1 = a1 ic1 + a2 v3,
// v2 = ic2 + a2 ic1 + a3 v3, ic1 = 2 v1 - ic1, ic2 = 2 v2 - ic2.
struct StateResponses {
    std::vector<double> ic1;
    std::vector<double> ic2;
};

StateResponses stateResponses(double cornerHz) {
    const double g = prewarped(cornerHz);
    const double a1 = 1.0 / (1.0 + g * (g + SQRT_TWO));
    const double a2 = g * a1;
    const double a3 = g * a2;
    StateResponses responses;
    double ic1 = 0.0, ic2 = 0.0;
    for (size_t n = 0; n < fx::test::framesFor(IMPULSE_RESPONSE_SECONDS); ++n) {
        const double v3 = (n == 0 ? 1.0 : 0.0) - ic2;
        const double v1 = a1 * ic1 + a2 * v3;
        const double v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        responses.ic1.push_back(ic1);
        responses.ic2.push_back(ic2);
    }
    return responses;
}

// Each state is a sum of past inputs weighted by its impulse response, so m frames after the input stops it is at
// most the input peak times the sum of the absolute response from m on. The first m where the two together are below
// EXACT_ZERO_BELOW: the states are flushed to 0 there, and the next outputs are exactly 0.
size_t svfFramesToExactZero(double cornerHz, double inputPeak) {
    const StateResponses responses = stateResponses(cornerHz);
    double tails = 0.0;
    size_t frames = responses.ic1.size();
    for (size_t m = responses.ic1.size(); m-- > 0;) {
        tails += std::fabs(responses.ic1[m]) + std::fabs(responses.ic2[m]);
        if (inputPeak * tails >= asDouble(fx::audio::EXACT_ZERO_BELOW)) break;
        frames = m;
    }
    return frames + 1;
}

struct TailRun {
    Svf svf;
    Outputs outputs;
    size_t zeroFrom;
};

// Full-scale noise at the lowest corner (the slowest decay), then 10 s of silence.
TailRun noiseThenSilence() {
    TailRun run;
    run.svf.setCornerHz(LOWEST_CORNER_HZ);
    Signal input = fx::test::whiteNoise(fx::test::framesFor(TAIL_NOISE_SECONDS), NOISE_LEVEL, NOISE_SEED);
    const size_t silenceStart = input.size();
    run.zeroFrom = silenceStart + fx::test::withTailMargin(svfFramesToExactZero(
                                      asDouble(LOWEST_CORNER_HZ), asDouble(fx::test::peak(input))));
    input.resize(silenceStart + fx::test::framesFor(TAIL_SECONDS), 0.0f);
    run.outputs = throughSvf(run.svf, input);
    return run;
}

void testAfterNoiseBothOutputsEndInExactZeros() {
    const TailRun run = noiseThenSilence();
    TEST_ASSERT_TRUE_MESSAGE(run.zeroFrom < run.outputs.lowpass.size(), "the bound is past the end of the run");
    for (Output output : OUTPUTS) {
        const Signal& signal = run.outputs.of(output);
        for (size_t n = run.zeroFrom; n < signal.size(); ++n) {
            if (!(signal[n] == 0.0f))
                failWith("%s: %.3g at frame %zu, exact 0 from frame %zu", nameOf(output), asDouble(signal[n]), n,
                         run.zeroFrom);
        }
    }
}

// A guard on the flush, beside the exact-zero test above. That test sees only the two outputs at silence; this one
// shows that the whole filter is back to its initial state: a state the outputs do not show at silence (a band-pass
// state left over, or a flush that cleared one state of the pair and not the other) would change the impulse response,
// which must equal that of a new filter bit for bit.
void testAfterTheTailAnImpulseGivesTheResponseOfANewFilter() {
    TailRun run = noiseThenSilence();
    const Signal impulse = fx::test::impulse(IMPULSE_RESPONSE_FRAMES, 0);
    const Outputs expected = throughSvfAt(LOWEST_CORNER_HZ, impulse);
    const Outputs actual = throughSvf(run.svf, impulse);
    for (Output output : OUTPUTS) {
        for (size_t n = 0; n < impulse.size(); ++n) {
            if (!(actual.of(output)[n] == expected.of(output)[n]))
                failWith("%s, frame %zu: %.9g, a new filter gives %.9g", nameOf(output), n,
                         asDouble(actual.of(output)[n]), asDouble(expected.of(output)[n]));
        }
    }
}

// ---- No state stays a denormal while the other one holds a value.

constexpr float CONSTANT_CORNER_HZ = 1000.0f;
constexpr float CONSTANT_LEVEL = 0.5f;
// Far past the settling of a 1 kHz corner (time constant 0.2 ms): the band-pass state has decayed below FLT_MIN and
// only arithmetic on whatever is left of it runs from here on.
constexpr float CONSTANT_SETTLE_SECONDS = 0.5f;
constexpr float CONSTANT_WATCH_SECONDS = 1.0f;

// A constant input holds the low-pass state at the input while the band-pass state decays towards 0: the pair is not
// silent, so only a flush of the band-pass state on its own keeps it from sticking in the denormals. The outputs
// cannot show it (a denormal added to the held value rounds away), so the test watches the floating-point underflow
// flag, which every arithmetic result in the denormal range raises: once settled, a filter whose states are 0 or
// normal computes no such result.
void testAConstantInputLeavesNoStateInTheDenormals() {
    Svf svf;
    svf.setCornerHz(CONSTANT_CORNER_HZ);
    for (size_t n = 0; n < fx::test::framesFor(CONSTANT_SETTLE_SECONDS); ++n) svf.process(CONSTANT_LEVEL);
    std::feclearexcept(FE_UNDERFLOW);
    for (size_t n = 0; n < fx::test::framesFor(CONSTANT_WATCH_SECONDS); ++n) svf.process(CONSTANT_LEVEL);
    const bool underflowed = std::fetestexcept(FE_UNDERFLOW) != 0;
    TEST_ASSERT_FALSE_MESSAGE(underflowed, "a settled filter on a constant input still computes denormals");
}
}  // namespace

void runSvfTests() {
    RUN_TEST(testBothOutputsAreMinusThreeDecibelsAtTheCorner);
    RUN_TEST(testTheLowpassIsFlatADecadeBelowItsCornerAndFallsTwelveDecibelsPerOctaveAboveIt);
    RUN_TEST(testTheHighpassIsFlatADecadeAboveItsCornerAndFallsTwelveDecibelsPerOctaveBelowIt);
    RUN_TEST(testBothOutputsMatchTheBilinearButterworthResponse);
    RUN_TEST(testNeitherOutputHasAGainAboveOne);
    RUN_TEST(testForNoiseNeitherOutputPeaksAboveItsAbsoluteImpulseResponseSum);
    RUN_TEST(testACornerJumpingEveryBlockStaysFiniteAndBounded);
    RUN_TEST(testACornerSweptSmoothlyAcrossTwoOctavesMakesNoClick);
    RUN_TEST(testACornerOutsideTheRangeStaysFiniteAndBounded);
    RUN_TEST(testAfterNoiseBothOutputsEndInExactZeros);
    RUN_TEST(testAfterTheTailAnImpulseGivesTheResponseOfANewFilter);
    RUN_TEST(testAConstantInputLeavesNoStateInTheDenormals);
}
