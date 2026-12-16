// TONE as a filter (T13): a two-pole Butterworth high-pass blended with its input by the amount. Flat at amount 0,
// never a boost, the corner and the amount smoothed over TONE_SMOOTHING_MS, the coefficients updated every
// TONE_COEFFICIENT_FRAMES frames, never per sample.
#include <unity.h>

#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <limits>
#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "dsp/smoother.h"
#include "dsp/svf.h"
#include "effects/tone_filter.h"
#include "fx_config.h"
#include "generators.h"
#include "panel/panel_state.h"
#include "panel/panel_voicing.h"
#include "tail_bounds.h"

using fx::effects::ToneFilter;
using fx::test::Signal;
using fx::tone::TONE_AT_KNOB_MAX_HZ;
using fx::tone::TONE_AT_KNOB_MIN_HZ;
using fx::tone::TONE_SMOOTHING_MS;

namespace {
constexpr float FULL_SCALE = 1.0f;
constexpr float NOISE_SECONDS = 0.5f;
constexpr uint32_t NOISE_SEED = 37;
constexpr uint32_t SETTINGS_SEED = 101;
constexpr uint32_t OTHER_SETTINGS_SEED = 202;
constexpr float SINE_SECONDS = 1.0f;
// Four cycles of the lowest probe (a decade below 40 Hz) are too few for a clean single-bin measurement.
constexpr float LOW_SINE_SECONDS = 4.0f;
constexpr float MIDDLE_CORNER_HZ = 500.0f;
constexpr float SAMPLED_CORNERS_HZ[] = {TONE_AT_KNOB_MIN_HZ, MIDDLE_CORNER_HZ, TONE_AT_KNOB_MAX_HZ};
constexpr float CORNER_GAIN_DB = -3.0103f;
// The Butterworth is -3 dB exactly at its prewarped corner; the rest is the window of the measurement.
constexpr float CORNER_TOLERANCE_DB = 0.5f;
// A two-pole high-pass is 40 dB down a decade below its corner; a one-pole (20 dB) fails this.
constexpr float DECADE_BELOW_MAX_DB = -35.0f;
// A two-pole Butterworth high-pass is -0.0004 dB a decade above its corner; the rest is the window.
constexpr float DECADE_ABOVE_TOLERANCE_DB = 0.5f;
// The measurement of a flat response, not a boost: window and float rounding.
constexpr float NO_BOOST_TOLERANCE_DB = 0.01f;
constexpr float DECADE = 10.0f;
constexpr float HALF_OCTAVE = 1.41421356f;
constexpr float OCTAVE = 2.0f;
// From below the lowest corner to near Nyquist: a boost would show at a corner, in the lows or in the highs.
constexpr float LOWEST_PROBE_HZ = 30.0f;
constexpr float HIGHEST_PROBE_HZ = 15000.0f;
constexpr float FLAT = 0.0f;
constexpr float FULL_AMOUNT = 1.0f;
constexpr float AMOUNTS_THAT_MUST_NOT_BOOST[] = {0.1f, 0.25f, 0.5f, 0.75f, 1.0f};
constexpr float TAIL_AMOUNTS[] = {0.7f, 1.0f};
constexpr float STAYS_SILENT_SECONDS = 0.5f;
constexpr float RANDOM_MOVES_SECONDS = 10.0f;
constexpr float DC_LEVEL = 0.5f;
constexpr float DC_SECONDS = 2.0f;
// What is left of a held DC input after the bound, of full scale (-120 dB): rounding in the settled states.
constexpr double DC_LEFT_AFTER_THE_BOUND = 1e-6;
constexpr float RUN_BEFORE_A_STEP_SECONDS = 0.5f;
constexpr float RUN_AFTER_A_STEP_SECONDS = 0.5f;
// A glide that reaches 1 % in TONE_SMOOTHING_MS moves in its first sample at most the share a one-pole of that time
// moves (a one-pole starts fastest; two in a row start far slower). The high-pass of a settled DC is a rounding error
// of 0, not exactly 0, so the share is allowed to be this much larger.
constexpr float FIRST_STEP_ALLOWANCE = 1.01f;
// A glide with no kink at its start moves first by a small share of its steepest move (two one-poles in a row: about
// e times one stage's share, under 0.01); a one-pole's first move is its steepest (share 1).
constexpr float FIRST_MOVE_MAX_SHARE = 0.1f;
// The same filter built from its level 3 parts gives the same samples up to float rounding.
constexpr float REFERENCE_TOLERANCE = 1e-6f;
// Updating the coefficients every sample, instead of every TONE_COEFFICIENT_FRAMES, must show far above the tolerance.
constexpr float PER_SAMPLE_UPDATE_MIN_DIFFERENCE = 1e-4f;
constexpr float REFERENCE_MOVE_EVERY_SECONDS = 0.1f;
// The panel voicing's corner at TONE 1 is the configured maximum to within this share.
constexpr float CORNER_AT_TONE_MAX_TOLERANCE = 0.1f;
constexpr float TONE_STEP = 0.1f;
constexpr int TONE_STEPS = 10;
// The -3 dB point is found by bisection in octaves between these ends, to well under a percent.
constexpr float CORNER_SEARCH_LOWEST_HZ = 10.0f;
constexpr float CORNER_SEARCH_HIGHEST_HZ = 10000.0f;
constexpr int CORNER_SEARCH_STEPS = 20;
constexpr float ABOVE_RANGE_HZ = 1e6f;
constexpr float BELOW_RANGE_HZ = -100.0f;
constexpr float ABOVE_RANGE_AMOUNT = 2.0f;
constexpr float BELOW_RANGE_AMOUNT = -1.0f;
constexpr float NAN_VALUE = std::numeric_limits<float>::quiet_NaN();
constexpr float INFINITE = std::numeric_limits<float>::infinity();
constexpr double MS_PER_SECOND = 1000.0;
constexpr double PI = 3.14159265358979323846;
// ln(100): a one-pole smoother is within 1 % of its target after TONE_SMOOTHING_MS, ln(100) time constants.
constexpr double LN_OF_ONE_HUNDRED = 4.605170185988091;
// The two Svf states together hold at most about 2.05 times the input peak (the summed magnitudes of their impulse
// responses at the lowest corner: 0.95 and 1.09), and with zero input their sum can sit above the pole radius's fall
// by up to about 2.6 (the two-pole's eigenvectors are not orthogonal). 8 covers both; it costs a few hundred frames.
constexpr double SVF_STATE_BOUND_PER_INPUT_PEAK = 8.0;

struct ToneSetting {
    float hz;
    float amount;
};

size_t framesFor(float seconds) { return fx::test::framesFor(seconds); }

size_t blockBoundaryAt(float seconds) {
    const size_t block = fx::audio::BLOCK_FRAMES;
    return (framesFor(seconds) + block - 1) / block * block;
}

// A new filter, set once per block from `settingAt(startFrame)`, as the panel arrives.
Signal throughToneOver(const Signal& input, const std::function<ToneSetting(size_t)>& settingAt) {
    ToneFilter tone;
    Signal output;
    output.reserve(input.size());
    const size_t block = fx::audio::BLOCK_FRAMES;
    for (size_t start = 0; start < input.size(); start += block) {
        const ToneSetting setting = settingAt(start);
        tone.set(setting.hz, setting.amount);
        for (size_t n = start; n < input.size() && n < start + block; ++n) output.push_back(tone.process(input[n]));
    }
    return output;
}

Signal throughTone(float toneHz, float amount, const Signal& input) {
    return throughToneOver(input, [=](size_t) { return ToneSetting{toneHz, amount}; });
}

float gainDb(float toneHz, float amount, float frequencyHz, float seconds = SINE_SECONDS) {
    const Signal input = fx::test::sine(framesFor(seconds), frequencyHz, FULL_SCALE);
    return fx::test::gainDbAt(input, throughTone(toneHz, amount, input), frequencyHz);
}

Signal fullScaleNoise(float seconds) { return fx::test::whiteNoise(framesFor(seconds), FULL_SCALE, NOISE_SEED); }

// The frames from `from` up to `until` (or the end) where two signals of the same length are not equal.
size_t framesThatDiffer(const Signal& a, const Signal& b, size_t from, size_t until = SIZE_MAX) {
    size_t differences = 0;
    for (size_t n = from; n < a.size() && n < until; ++n) {
        if (a[n] != b[n]) ++differences;
    }
    return differences;
}

float largestDifference(const Signal& a, const Signal& b) {
    float largest = 0.0f;
    for (size_t n = 0; n < a.size(); ++n) largest = std::fmax(largest, std::fabs(a[n] - b[n]));
    return largest;
}

// One random setting per block across the whole range: the corner on the knob's exponential curve, the amount on a
// straight line. Uniform noise in -1..1 is the source of the random numbers, so every run is the same.
class RandomSettings {
 public:
    RandomSettings(size_t frames, uint32_t seed)
        : corners_(fx::test::whiteNoise(blocksIn(frames), FULL_SCALE, seed)),
          amounts_(fx::test::whiteNoise(blocksIn(frames), FULL_SCALE, seed + 1)) {}

    ToneSetting at(size_t startFrame) const {
        const size_t block = startFrame / fx::audio::BLOCK_FRAMES;
        return {fx::panel::onExponentialCurve(unit(corners_[block]), TONE_AT_KNOB_MIN_HZ, TONE_AT_KNOB_MAX_HZ),
                unit(amounts_[block])};
    }

 private:
    static size_t blocksIn(size_t frames) { return frames / fx::audio::BLOCK_FRAMES + 1; }
    static float unit(float noise) { return 0.5f * (noise + 1.0f); }

    Signal corners_;
    Signal amounts_;
};

// The frames the amount takes to glide from 1 to exact 0 (below EXACT_ZERO_BELOW, where it is flushed). A glide that is
// within 1 % of a step after TONE_SMOOTHING_MS falls by at least 100 in every further TONE_SMOOTHING_MS (a one-pole
// exactly; two in a row, (1 + x) e^-x, by e^-x (1 + (k + 1) x) / (1 + k x) <= e^-x (1 + x) = 0.01), so
// ln(1 / EXACT_ZERO_BELOW) / ln(100) smoothing times, 7.5 of them, bound it; with the tail margin, and a frame to land.
size_t amountFramesToExactZero() {
    const double smoothingTimes = std::log(1.0 / static_cast<double>(fx::audio::EXACT_ZERO_BELOW)) / LN_OF_ONE_HUNDRED;
    const double frames = smoothingTimes * static_cast<double>(TONE_SMOOTHING_MS) * fx::test::SAMPLE_RATE_HZ_DOUBLE /
                          MS_PER_SECOND;
    return fx::test::withTailMargin(static_cast<size_t>(std::ceil(frames))) + 1;
}

// The TPT SVF's poles are the bilinear images of the Butterworth poles e^(+-j 3 pi / 4) at the prewarped corner:
// z = (1 + g s) / (1 - g s), g = tan(pi fc / fs) (Zavalishin, The Art of VA Filter Design, ch. 3). With zero input its
// states fall by |z| per sample.
double svfPoleRadius(float cornerHz) {
    const double g = std::tan(PI * static_cast<double>(cornerHz) / fx::test::SAMPLE_RATE_HZ_DOUBLE);
    const std::complex<double> gs = g * std::polar(1.0, 3.0 * PI / 4.0);
    return std::abs((1.0 + gs) / (1.0 - gs));
}

// From the end of the input, at a corner at or above `cornerHz`: the Svf states fall from their bound below
// EXACT_ZERO_BELOW, are flushed as a pair, and the next output (0 input less 0 states, blended) is exactly 0.
size_t svfFramesToExactZero(float cornerHz, double inputPeak) {
    return fx::test::framesToFallBelow(SVF_STATE_BOUND_PER_INPUT_PEAK * inputPeak, svfPoleRadius(cornerHz), 1) + 1;
}

// The tail bound of TONE: the corner gets to within 1 % of the lowest within TONE_SMOOTHING_MS, and from there the
// filter falls at least as fast as at the lowest corner; with the tail margin.
size_t toneFramesToExactZero(double inputPeak) {
    return fx::test::withTailMargin(framesFor(TONE_SMOOTHING_MS / static_cast<float>(MS_PER_SECOND)) +
                                    svfFramesToExactZero(TONE_AT_KNOB_MIN_HZ, inputPeak));
}

// The frames a held DC input takes to fall below DC_LEFT_AFTER_THE_BOUND at the output: the states start at most
// their bound times the DC away from their settled values and fall by the pole radius of the lowest corner.
size_t dcFramesToRemove(double dcLevel) {
    const double fall = std::log(DC_LEFT_AFTER_THE_BOUND / (SVF_STATE_BOUND_PER_INPUT_PEAK * dcLevel));
    const double fallPerFrame = std::log(svfPoleRadius(TONE_AT_KNOB_MIN_HZ));
    return fx::test::withTailMargin(static_cast<size_t>(std::ceil(fall / fallPerFrame)));
}

// Two equal one-poles in a row are within 1 % of a step after the root of (1 + x) e^-x = 0.01 time constants.
constexpr double GLIDE_TIME_CONSTANTS_TO_ONE_PERCENT = 6.638352067993812;

// One setting's glide over TONE_SMOOTHING_MS as the filter documents it: two Smoothers in a row, each taking its share
// of the smoothing time, the second one following the first every sample.
class ReferenceGlide {
 public:
    ReferenceGlide() {
        const float stageMs =
            static_cast<float>(LN_OF_ONE_HUNDRED / GLIDE_TIME_CONSTANTS_TO_ONE_PERCENT) * TONE_SMOOTHING_MS;
        first_.setTimeMs(stageMs);
        second_.setTimeMs(stageMs);
    }

    void setTarget(float target) {
        first_.setTarget(target);
        second_.setTarget(first_.value());
    }

    float next() {
        second_.setTarget(first_.next());
        return second_.next();
    }

 private:
    fx::dsp::Smoother first_;
    fx::dsp::Smoother second_;
};

// The filter built from its level 3 parts: both settings glide per sample, the Svf corner is set from the gliding
// corner every `coefficientFrames` frames and held between, and the output is the input blended with the high-pass.
class ReferenceTone {
 public:
    explicit ReferenceTone(size_t coefficientFrames) : coefficientFrames_(coefficientFrames) {}

    void set(const ToneSetting& setting) {
        corner_.setTarget(setting.hz);
        amount_.setTarget(setting.amount);
    }

    float process(float input) {
        const float cornerHz = corner_.next();
        if (frame_++ % coefficientFrames_ == 0) svf_.setCornerHz(cornerHz);
        svf_.process(input);
        return input + amount_.next() * (svf_.highpass() - input);
    }

 private:
    fx::dsp::Svf svf_;
    ReferenceGlide corner_;
    ReferenceGlide amount_;
    size_t coefficientFrames_;
    size_t frame_ = 0;
};

Signal throughReference(size_t coefficientFrames, const Signal& input,
                        const std::function<ToneSetting(size_t)>& settingAt) {
    ReferenceTone tone(coefficientFrames);
    Signal output;
    output.reserve(input.size());
    const size_t block = fx::audio::BLOCK_FRAMES;
    for (size_t start = 0; start < input.size(); start += block) {
        tone.set(settingAt(start));
        for (size_t n = start; n < input.size() && n < start + block; ++n) output.push_back(tone.process(input[n]));
    }
    return output;
}

// The -3 dB point of TONE at full amount, by bisection in octaves (the response of a high-pass rises with frequency).
float measuredCornerHz(float toneHz) {
    float lowHz = CORNER_SEARCH_LOWEST_HZ;
    float highHz = CORNER_SEARCH_HIGHEST_HZ;
    for (int step = 0; step < CORNER_SEARCH_STEPS; ++step) {
        const float middleHz = std::sqrt(lowHz * highHz);
        (gainDb(toneHz, FULL_AMOUNT, middleHz) < CORNER_GAIN_DB ? lowHz : highHz) = middleHz;
    }
    return std::sqrt(lowHz * highHz);
}

float panelCornerHz(float tone) {
    fx::panel::PanelState panel;
    panel.tone = tone;
    return fx::panel::parametersFor(panel).toneHz;
}

std::vector<float> probesAround(float cornerHz) {
    std::vector<float> probes = {LOWEST_PROBE_HZ, HIGHEST_PROBE_HZ};
    for (float hz : {cornerHz / OCTAVE, cornerHz / HALF_OCTAVE, cornerHz, cornerHz * HALF_OCTAVE, cornerHz * OCTAVE}) {
        if (hz >= LOWEST_PROBE_HZ && hz <= HIGHEST_PROBE_HZ) probes.push_back(hz);
    }
    return probes;
}

// ---- Criterion 1: flat at minimum, exactly.

void testAtAmountZeroTheToneReturnsItsInputExactly() {
    const Signal noise = fullScaleNoise(NOISE_SECONDS);
    for (float toneHz : SAMPLED_CORNERS_HZ) {
        TEST_ASSERT_EQUAL_size_t(0, framesThatDiffer(throughTone(toneHz, FLAT, noise), noise, 0));
    }
}

void testAtAmountZeroTheToneIsExactAgainAfterRunningAtAnyOtherSetting() {
    const size_t settleAt = blockBoundaryAt(NOISE_SECONDS);
    const size_t exactFrom = settleAt + amountFramesToExactZero();
    const Signal noise = fx::test::whiteNoise(exactFrom + framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    for (float runHz : SAMPLED_CORNERS_HZ) {
        for (float toneHz : SAMPLED_CORNERS_HZ) {
            const Signal output = throughToneOver(noise, [=](size_t start) {
                return start < settleAt ? ToneSetting{runHz, FULL_AMOUNT} : ToneSetting{toneHz, FLAT};
            });
            TEST_ASSERT_EQUAL_size_t(0, framesThatDiffer(output, noise, exactFrom));
        }
    }
}

// ---- Criterion 2: never a boost.

void testTheToneNeverBoosts() {
    for (float amount : AMOUNTS_THAT_MUST_NOT_BOOST) {
        for (float toneHz : SAMPLED_CORNERS_HZ) {
            for (float frequencyHz : probesAround(toneHz)) {
                TEST_ASSERT_TRUE(gainDb(toneHz, amount, frequencyHz) <= NO_BOOST_TOLERANCE_DB);
            }
        }
    }
}

// ---- Criterion 3: a two-pole high-pass at full amount, with its corner at the setting.

void testAtAmountOneTheToneIsATwoPoleHighpassAtTheCorner() {
    for (float cornerHz : SAMPLED_CORNERS_HZ) {
        TEST_ASSERT_TRUE(gainDb(cornerHz, FULL_AMOUNT, cornerHz / DECADE, LOW_SINE_SECONDS) <= DECADE_BELOW_MAX_DB);
        TEST_ASSERT_FLOAT_WITHIN(CORNER_TOLERANCE_DB, CORNER_GAIN_DB, gainDb(cornerHz, FULL_AMOUNT, cornerHz));
        TEST_ASSERT_FLOAT_WITHIN(DECADE_ABOVE_TOLERANCE_DB, 0.0f, gainDb(cornerHz, FULL_AMOUNT, cornerHz * DECADE));
    }
}

// ---- Criterion 4: the corner rises with TONE through the panel voicing.

void testTheCornerRisesWithToneThroughThePanelVoicing() {
    float previousHz = 0.0f;
    for (int step = 1; step <= TONE_STEPS; ++step) {
        const float cornerHz = measuredCornerHz(panelCornerHz(TONE_STEP * static_cast<float>(step)));
        TEST_ASSERT_TRUE_MESSAGE(cornerHz > previousHz, "the corner did not rise with TONE");
        previousHz = cornerHz;
    }
    TEST_ASSERT_FLOAT_WITHIN(CORNER_AT_TONE_MAX_TOLERANCE * TONE_AT_KNOB_MAX_HZ, TONE_AT_KNOB_MAX_HZ, previousHz);
}

// ---- Criterion 5: a step glides from the old output.

// A held DC input: at amount 0 the output is the DC, at amount 1 the high-pass has removed it (and moving the corner
// leaves a settled DC alone), so the two outputs are DC_LEVEL apart and the first sample after a step shows how far
// the step went at once.
void assertAStepGlidesFromTheOldOutput(const ToneSetting& before, const ToneSetting& after) {
    const size_t stepAt = blockBoundaryAt(RUN_BEFORE_A_STEP_SECONDS);
    const Signal dc(stepAt + framesFor(RUN_AFTER_A_STEP_SECONDS), DC_LEVEL);
    const Signal output = throughToneOver(dc, [&](size_t start) { return start < stepAt ? before : after; });
    const float firstShare = 1.0f - fx::dsp::onePoleKeepPerFrame(TONE_SMOOTHING_MS);
    const float oldOutput = output[stepAt - 1];
    const float newOutput = output.back();
    TEST_ASSERT_TRUE_MESSAGE(std::fabs(newOutput - oldOutput) > DC_LEVEL / 2.0f, "the step changed nothing");
    TEST_ASSERT_TRUE_MESSAGE(
        std::fabs(output[stepAt] - oldOutput) <= FIRST_STEP_ALLOWANCE * firstShare * std::fabs(newOutput - oldOutput),
        "the first sample after the step is not one smoothing step from the old output");
}

void testTurningToneUpAtOnceGlidesFromTheOldOutput() {
    assertAStepGlidesFromTheOldOutput({TONE_AT_KNOB_MIN_HZ, FLAT}, {TONE_AT_KNOB_MAX_HZ, FULL_AMOUNT});
}

void testTurningToneDownAtOnceGlidesFromTheOldOutput() {
    assertAStepGlidesFromTheOldOutput({TONE_AT_KNOB_MAX_HZ, FULL_AMOUNT}, {TONE_AT_KNOB_MIN_HZ, FLAT});
}

// A glide starts without a kink in its slope: the output's first move after a step is a small share of its steepest
// one. A one-pole's first move is its steepest, and that kink against a near-silent output (TONE 1 leaves little of a
// low voice) is a click.
void assertAStepStartsWithoutAKink(const ToneSetting& before, const ToneSetting& after) {
    const size_t stepAt = blockBoundaryAt(RUN_BEFORE_A_STEP_SECONDS);
    const Signal dc(stepAt + framesFor(RUN_AFTER_A_STEP_SECONDS), DC_LEVEL);
    const Signal output = throughToneOver(dc, [&](size_t start) { return start < stepAt ? before : after; });
    float steepest = 0.0f;
    for (size_t n = stepAt; n < output.size(); ++n) {
        steepest = std::fmax(steepest, std::fabs(output[n] - output[n - 1]));
    }
    TEST_ASSERT_TRUE_MESSAGE(steepest > 0.0f, "the step changed nothing");
    TEST_ASSERT_TRUE_MESSAGE(std::fabs(output[stepAt] - output[stepAt - 1]) <= FIRST_MOVE_MAX_SHARE * steepest,
                             "the glide starts with a kink");
}

void testTurningToneUpAtOnceStartsWithoutAKink() {
    assertAStepStartsWithoutAKink({TONE_AT_KNOB_MIN_HZ, FLAT}, {TONE_AT_KNOB_MAX_HZ, FULL_AMOUNT});
}

void testTurningToneDownAtOnceStartsWithoutAKink() {
    assertAStepStartsWithoutAKink({TONE_AT_KNOB_MAX_HZ, FULL_AMOUNT}, {TONE_AT_KNOB_MIN_HZ, FLAT});
}

// ---- Criterion 6: the corner is set at most once every TONE_COEFFICIENT_FRAMES frames.

// The corner and the amount jump every REFERENCE_MOVE_EVERY_SECONDS, so the corner is always gliding somewhere.
void testTheCoefficientsFollowTheSmoothedCornerOnlyEveryCoefficientInterval() {
    const Signal noise = fullScaleNoise(RANDOM_MOVES_SECONDS / DECADE);
    const RandomSettings settings(noise.size(), SETTINGS_SEED);
    const size_t moveEvery = blockBoundaryAt(REFERENCE_MOVE_EVERY_SECONDS);
    const auto settingAt = [&](size_t start) { return settings.at(start / moveEvery * moveEvery); };
    const Signal output = throughToneOver(noise, settingAt);
    const Signal onTheInterval =
        throughReference(static_cast<size_t>(fx::tone::TONE_COEFFICIENT_FRAMES), noise, settingAt);
    const Signal everySample = throughReference(1, noise, settingAt);
    TEST_ASSERT_TRUE_MESSAGE(largestDifference(onTheInterval, everySample) > PER_SAMPLE_UPDATE_MIN_DIFFERENCE,
                             "the update interval is not observable");
    TEST_ASSERT_TRUE_MESSAGE(largestDifference(output, onTheInterval) <= REFERENCE_TOLERANCE,
                             "the coefficients do not follow the smoothed corner on the interval");
}

// ---- Criterion 7: stable and quiet while moving.

void testRandomMovesKeepTheOutputFiniteBoundedAndNormal() {
    const Signal noise = fullScaleNoise(RANDOM_MOVES_SECONDS);
    const RandomSettings settings(noise.size(), SETTINGS_SEED);
    const Signal output = throughToneOver(noise, [&](size_t start) { return settings.at(start); });
    TEST_ASSERT_FALSE_MESSAGE(fx::test::containsNanOrInf(output), "NaN or Inf in the output");
    TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(output) <= fx::effects::TONE_PEAK_GAIN_BOUND * FULL_SCALE,
                             "a sample above the peak bound");
    TEST_ASSERT_FALSE_MESSAGE(fx::test::containsSubnormal(output), "a denormal in the output");
}

// The input that makes the largest peak: full scale with the signs of the impulse response, reversed, so the last
// output sample is the impulse response's summed magnitude. At the lowest corner and the full amount it is largest.
void testTheWorstEdgeStaysUnderThePeakBound() {
    const size_t frames = framesFor(NOISE_SECONDS);
    const Signal response = throughTone(TONE_AT_KNOB_MIN_HZ, FULL_AMOUNT, fx::test::impulse(frames, 0, FULL_SCALE));
    Signal worstInput(frames);
    for (size_t n = 0; n < frames; ++n) worstInput[n] = response[frames - 1 - n] < 0.0f ? -FULL_SCALE : FULL_SCALE;
    const Signal output = throughTone(TONE_AT_KNOB_MIN_HZ, FULL_AMOUNT, worstInput);
    TEST_ASSERT_TRUE_MESSAGE(std::fabs(output.back()) > FULL_SCALE, "the worst edge did not overshoot");
    TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(output) <= fx::effects::TONE_PEAK_GAIN_BOUND * FULL_SCALE,
                             "a sample above the peak bound");
}

void testAHeldDcInputIsRemovedWhileTheCornerMoves() {
    const Signal dc(framesFor(DC_SECONDS), DC_LEVEL);
    const RandomSettings settings(dc.size(), OTHER_SETTINGS_SEED);
    const Signal output =
        throughToneOver(dc, [&](size_t start) { return ToneSetting{settings.at(start).hz, FULL_AMOUNT}; });
    const size_t removedFrom = dcFramesToRemove(DC_LEVEL);
    TEST_ASSERT_TRUE(removedFrom < output.size());
    const Signal rest = fx::test::slice(output, removedFrom, output.size() - removedFrom);
    TEST_ASSERT_TRUE_MESSAGE(static_cast<double>(fx::test::peak(rest)) <= DC_LEFT_AFTER_THE_BOUND,
                             "DC left after the bound");
}

void testToneReturningToZeroIsExactAgainAfterTheAmountSmoothing() {
    const size_t movesFrom = blockBoundaryAt(NOISE_SECONDS);
    const size_t movesUntil = movesFrom + blockBoundaryAt(SINE_SECONDS);
    const size_t exactFrom = movesUntil + amountFramesToExactZero();
    const Signal noise = fx::test::whiteNoise(exactFrom + framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    const RandomSettings settings(noise.size(), SETTINGS_SEED);
    const Signal output = throughToneOver(noise, [&](size_t start) {
        return start >= movesFrom && start < movesUntil ? settings.at(start) : ToneSetting{TONE_AT_KNOB_MIN_HZ, FLAT};
    });
    TEST_ASSERT_EQUAL_size_t(0, framesThatDiffer(output, noise, 0, movesFrom));
    TEST_ASSERT_TRUE_MESSAGE(framesThatDiffer(output, noise, movesFrom, movesUntil) > 0, "the moves changed nothing");
    TEST_ASSERT_EQUAL_size_t(0, framesThatDiffer(output, noise, exactFrom));
}

// ---- Criterion 8: exact-zero tails.

void testAfterTheInputStopsTheToneHoldsExactZerosWithinTheBound() {
    const Signal noise = fullScaleNoise(NOISE_SECONDS);
    const size_t inputEnd = noise.size();
    const size_t zeroFrom = inputEnd + toneFramesToExactZero(FULL_SCALE);
    Signal input = noise;
    input.resize(zeroFrom + framesFor(STAYS_SILENT_SECONDS), 0.0f);
    for (float amount : TAIL_AMOUNTS) {
        const Signal output = throughTone(TONE_AT_KNOB_MIN_HZ, amount, input);
        for (size_t n = zeroFrom; n < output.size(); ++n) {
            TEST_ASSERT_TRUE_MESSAGE(output[n] == 0.0f, "not exactly 0 within the tail bound");
        }
        TEST_ASSERT_FALSE_MESSAGE(fx::test::containsSubnormal(output), "a denormal in the tail");
    }
}

// The knob goes down as the input stops: the corner glides from the top to the lowest during the tail.
void testAfterTheInputStopsWithToneTurningDownTheToneHoldsExactZerosWithinTheBound() {
    const size_t inputEnd = blockBoundaryAt(NOISE_SECONDS);
    const size_t zeroFrom = inputEnd + toneFramesToExactZero(FULL_SCALE);
    Signal input = fx::test::whiteNoise(inputEnd, FULL_SCALE, NOISE_SEED);
    input.resize(zeroFrom + framesFor(STAYS_SILENT_SECONDS), 0.0f);
    for (float amount : TAIL_AMOUNTS) {
        const Signal output = throughToneOver(input, [=](size_t start) {
            return ToneSetting{start < inputEnd ? TONE_AT_KNOB_MAX_HZ : TONE_AT_KNOB_MIN_HZ, amount};
        });
        for (size_t n = zeroFrom; n < output.size(); ++n) {
            TEST_ASSERT_TRUE_MESSAGE(output[n] == 0.0f, "not exactly 0 within the tail bound");
        }
        TEST_ASSERT_FALSE_MESSAGE(fx::test::containsSubnormal(output), "a denormal in the tail");
    }
}

// ---- Criterion 9: out-of-range settings are kept in range.

void assertSameOutput(const Signal& expected, const Signal& output) {
    TEST_ASSERT_FALSE_MESSAGE(fx::test::containsNanOrInf(output), "NaN or Inf in the output");
    TEST_ASSERT_EQUAL_size_t(0, framesThatDiffer(output, expected, 0));
}

// NaN, 0 and below give the lowest corner (a corner at 0 Hz would freeze the Svf and leave a DC offset); infinity
// and above the range give the highest.
void testOutOfRangeCornersAreKeptInRange() {
    const Signal noise = fullScaleNoise(NOISE_SECONDS);
    const Signal atLowest = throughTone(TONE_AT_KNOB_MIN_HZ, FULL_AMOUNT, noise);
    const Signal atHighest = throughTone(TONE_AT_KNOB_MAX_HZ, FULL_AMOUNT, noise);
    for (float toneHz : {NAN_VALUE, -NAN_VALUE, FLAT, BELOW_RANGE_HZ, -INFINITE}) {
        assertSameOutput(atLowest, throughTone(toneHz, FULL_AMOUNT, noise));
    }
    for (float toneHz : {ABOVE_RANGE_HZ, INFINITE}) {
        assertSameOutput(atHighest, throughTone(toneHz, FULL_AMOUNT, noise));
    }
}

// NaN and below 0 are flat; infinity and above 1 are the full amount.
void testOutOfRangeAmountsAreKeptInRange() {
    const Signal noise = fullScaleNoise(NOISE_SECONDS);
    const Signal atFull = throughTone(MIDDLE_CORNER_HZ, FULL_AMOUNT, noise);
    for (float amount : {NAN_VALUE, -NAN_VALUE, BELOW_RANGE_AMOUNT, -INFINITE}) {
        assertSameOutput(noise, throughTone(MIDDLE_CORNER_HZ, amount, noise));
    }
    for (float amount : {ABOVE_RANGE_AMOUNT, INFINITE}) {
        assertSameOutput(atFull, throughTone(MIDDLE_CORNER_HZ, amount, noise));
    }
}

// Out-of-range settings arriving while the filter runs, every block, never make it unstable.
void testOutOfRangeSettingsWhileRunningKeepTheOutputFinite() {
    constexpr float CORNERS[] = {NAN_VALUE, -INFINITE, INFINITE, ABOVE_RANGE_HZ, BELOW_RANGE_HZ, MIDDLE_CORNER_HZ};
    constexpr float AMOUNTS[] = {INFINITE, NAN_VALUE, ABOVE_RANGE_AMOUNT, -INFINITE, BELOW_RANGE_AMOUNT};
    constexpr size_t CORNER_COUNT = sizeof CORNERS / sizeof CORNERS[0];
    constexpr size_t AMOUNT_COUNT = sizeof AMOUNTS / sizeof AMOUNTS[0];
    const Signal noise = fullScaleNoise(NOISE_SECONDS);
    const Signal output = throughToneOver(noise, [&](size_t start) {
        const size_t block = start / fx::audio::BLOCK_FRAMES;
        return ToneSetting{CORNERS[block % CORNER_COUNT], AMOUNTS[block % AMOUNT_COUNT]};
    });
    TEST_ASSERT_FALSE_MESSAGE(fx::test::containsNanOrInf(output), "NaN or Inf in the output");
    TEST_ASSERT_TRUE(fx::test::peak(output) <= fx::effects::TONE_PEAK_GAIN_BOUND * FULL_SCALE);
}
}  // namespace

void runToneFilterTests() {
    RUN_TEST(testAtAmountZeroTheToneReturnsItsInputExactly);
    RUN_TEST(testAtAmountZeroTheToneIsExactAgainAfterRunningAtAnyOtherSetting);
    RUN_TEST(testTheToneNeverBoosts);
    RUN_TEST(testAtAmountOneTheToneIsATwoPoleHighpassAtTheCorner);
    RUN_TEST(testTheCornerRisesWithToneThroughThePanelVoicing);
    RUN_TEST(testTurningToneUpAtOnceGlidesFromTheOldOutput);
    RUN_TEST(testTurningToneDownAtOnceGlidesFromTheOldOutput);
    RUN_TEST(testTurningToneUpAtOnceStartsWithoutAKink);
    RUN_TEST(testTurningToneDownAtOnceStartsWithoutAKink);
    RUN_TEST(testTheCoefficientsFollowTheSmoothedCornerOnlyEveryCoefficientInterval);
    RUN_TEST(testRandomMovesKeepTheOutputFiniteBoundedAndNormal);
    RUN_TEST(testTheWorstEdgeStaysUnderThePeakBound);
    RUN_TEST(testAHeldDcInputIsRemovedWhileTheCornerMoves);
    RUN_TEST(testToneReturningToZeroIsExactAgainAfterTheAmountSmoothing);
    RUN_TEST(testAfterTheInputStopsTheToneHoldsExactZerosWithinTheBound);
    RUN_TEST(testAfterTheInputStopsWithToneTurningDownTheToneHoldsExactZerosWithinTheBound);
    RUN_TEST(testOutOfRangeCornersAreKeptInRange);
    RUN_TEST(testOutOfRangeAmountsAreKeptInRange);
    RUN_TEST(testOutOfRangeSettingsWhileRunningKeepTheOutputFinite);
}
