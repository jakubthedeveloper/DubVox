// TONE as a filter: a two-pole Butterworth high-pass blended with its input by the amount. Flat at amount 0,
// never a boost, the corner and the amount smoothed over TONE_SMOOTHING_MS, the coefficients updated every
// TONE_COEFFICIENT_FRAMES frames, never per sample.
#include <unity.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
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
#include "tail_bounds.h"

using fx::effects::ToneFilter;
using fx::test::Signal;
using fx::tone::TONE_AT_KNOB_MAX_HZ;
using fx::tone::TONE_AT_KNOB_MIN_HZ;
using fx::tone::TONE_PEAK_GAIN_BOUND;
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
constexpr float FULL_RESONANCE = 1.0f;
// An amount at which the knob has resonance (the high-pass is 0.7 of the blend there).
constexpr float RESONANT_AMOUNT = 0.7f;
constexpr float RESONANT_BOOST_MIN_DB = 2.5f;
constexpr float RESONANT_BOOST_MAX_DB = 5.5f;
constexpr float AMOUNTS_THAT_MUST_NOT_BOOST[] = {0.1f, 0.25f, 0.5f, 0.75f, 1.0f};
constexpr float TAIL_AMOUNTS[] = {0.7f, 1.0f};
constexpr float STAYS_SILENT_SECONDS = 0.5f;
constexpr float RANDOM_MOVES_SECONDS = 10.0f;
// Ten moves of the reference run: enough glides to see every coefficient interval at work, quick to compare.
constexpr float REFERENCE_RUN_SECONDS = 1.0f;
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
// TONE_SMOOTHING_MS is the time to within 1 % of a step; a fifth of it earlier the glide is not there yet.
constexpr float WITHIN_ONE_PERCENT = 0.01f;
constexpr float NOT_YET_SHARE_OF_THE_TIME = 0.8f;
// A filter that ran before its first setting has its states on the DC already: what is left is rounding.
constexpr float SETTLED_DC_LEFT = 1e-3f;
// A run of negative zeros inside the noise, as a silent stretch can give.
constexpr float NEGATIVE_ZEROS_FROM_SECONDS = 0.25f;
constexpr size_t NEGATIVE_ZERO_FRAMES = 256;
// A glide with no kink at its start moves first by a small share of its steepest move (two one-poles in a row: about
// e times one stage's share, under 0.01); a one-pole's first move is its steepest (share 1).
constexpr float FIRST_MOVE_MAX_SHARE = 0.1f;
// The same filter built from its level 3 parts gives the same samples up to float rounding.
constexpr float REFERENCE_TOLERANCE = 1e-6f;
// Updating the coefficients every sample, instead of every TONE_COEFFICIENT_FRAMES, must show far above the tolerance.
constexpr float PER_SAMPLE_UPDATE_MIN_DIFFERENCE = 1e-4f;
constexpr float REFERENCE_MOVE_EVERY_SECONDS = 0.1f;
// The measured corner at the highest setting is the configured maximum to within this share.
constexpr float CORNER_AT_MAX_TOLERANCE = 0.1f;
// The corners measured: a geometric grid from the lowest to the highest, in this many steps.
constexpr int CORNER_GRID_STEPS = 10;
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
// ln(100): a glide within 1 % of its target after TONE_SMOOTHING_MS.
constexpr double LN_OF_ONE_HUNDRED = 4.605170185988091;

struct ToneSetting {
    float hz;
    float amount;
    float resonance = 0.0f;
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
        tone.set(setting.hz, setting.amount, setting.resonance);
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

bool sameBits(float a, float b) {
    uint32_t aBits = 0;
    uint32_t bBits = 0;
    std::memcpy(&aBits, &a, sizeof aBits);
    std::memcpy(&bBits, &b, sizeof bBits);
    return aBits == bBits;
}

// The frames from `from` up to `until` (or the end) where two signals of the same length differ, bit for bit (so -0
// and +0 differ).
size_t framesThatDiffer(const Signal& a, const Signal& b, size_t from, size_t until = SIZE_MAX) {
    size_t differences = 0;
    for (size_t n = from; n < a.size() && n < until; ++n) {
        if (!sameBits(a[n], b[n])) ++differences;
    }
    return differences;
}

float largestDifference(const Signal& a, const Signal& b) {
    float largest = 0.0f;
    for (size_t n = 0; n < a.size(); ++n) largest = std::fmax(largest, std::fabs(a[n] - b[n]));
    return largest;
}

// The corner a share `unit` (0..1) of the way from the lowest to the highest in octaves.
float cornerAt(float unit) {
    return TONE_AT_KNOB_MIN_HZ * std::pow(TONE_AT_KNOB_MAX_HZ / TONE_AT_KNOB_MIN_HZ, unit);
}

// One random setting per block across the whole range: the corner evenly in octaves, the amount on a straight line.
// Uniform noise in -1..1 is the source of the random numbers, so every run is the same.
class RandomSettings {
 public:
    RandomSettings(size_t frames, uint32_t seed)
        : corners_(fx::test::whiteNoise(blocksIn(frames), FULL_SCALE, seed)),
          amounts_(fx::test::whiteNoise(blocksIn(frames), FULL_SCALE, seed + 1)) {}

    ToneSetting at(size_t startFrame) const {
        const size_t block = startFrame / fx::audio::BLOCK_FRAMES;
        return {cornerAt(unit(corners_[block])), unit(amounts_[block])};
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

// The tail bound of TONE, with the tail margin.
size_t toneFramesToExactZero(double inputPeak) {
    return fx::test::withTailMargin(fx::test::toneFramesToExactZero(inputPeak));
}

// The frames a held DC input takes to fall below DC_LEFT_AFTER_THE_BOUND at the output: the states start at most
// their bound times the DC away from their settled values and fall by the pole radius of the lowest corner.
size_t dcFramesToRemove(double dcLevel) {
    const double fall = std::log(DC_LEFT_AFTER_THE_BOUND / (fx::test::SVF_STATE_BOUND_PER_INPUT_PEAK * dcLevel));
    const double fallPerFrame = std::log(fx::test::svfPoleRadius(TONE_AT_KNOB_MIN_HZ));
    return fx::test::withTailMargin(static_cast<size_t>(std::ceil(fall / fallPerFrame)));
}

// The filter built from its level 3 parts: the amount glides every sample; the corner glide steps, and the Svf takes
// its value, every `coefficientFrames` frames; the output is the input blended with the high-pass.
class ReferenceTone {
 public:
    explicit ReferenceTone(int coefficientFrames) : coefficientFrames_(static_cast<size_t>(coefficientFrames)) {
        corner_.setTimeMs(TONE_SMOOTHING_MS, coefficientFrames);
        amount_.setTimeMs(TONE_SMOOTHING_MS);
    }

    void set(const ToneSetting& setting) {
        corner_.setTarget(setting.hz);
        amount_.setTarget(setting.amount);
    }

    float process(float input) {
        if (frame_++ % coefficientFrames_ == 0) svf_.setCornerHz(corner_.next());
        svf_.process(input);
        return input + amount_.next() * (svf_.highpass() - input);
    }

 private:
    fx::dsp::Svf svf_;
    fx::dsp::TwoStageSmoother corner_;
    fx::dsp::TwoStageSmoother amount_;
    size_t coefficientFrames_;
    size_t frame_ = 0;
};

Signal throughReference(int coefficientFrames, const Signal& input,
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

// At amount 0 the output is the input itself: a negative zero stays a negative zero, whatever the high-pass holds.
void testAtAmountZeroANegativeZeroStaysANegativeZero() {
    Signal input = fullScaleNoise(NOISE_SECONDS);
    const size_t zerosFrom = framesFor(NEGATIVE_ZEROS_FROM_SECONDS);
    for (size_t n = zerosFrom; n < zerosFrom + NEGATIVE_ZERO_FRAMES; ++n) input[n] = -0.0f;
    for (float toneHz : SAMPLED_CORNERS_HZ) {
        const Signal output = throughTone(toneHz, FLAT, input);
        TEST_ASSERT_EQUAL_size_t(0, framesThatDiffer(output, input, 0));
        for (size_t n = zerosFrom; n < zerosFrom + NEGATIVE_ZERO_FRAMES; ++n) {
            TEST_ASSERT_TRUE_MESSAGE(std::signbit(output[n]), "a negative zero lost its sign");
        }
    }
}

// Before its first setting a filter is flat, and its high-pass runs at the lowest corner (never at 0 Hz, where its
// states would freeze), so when TONE first turns up on a held DC the high-pass has removed it already.
void testBeforeItsFirstSettingTheToneIsFlatAndAtTheLowestCorner() {
    const size_t setAt = blockBoundaryAt(NOISE_SECONDS);
    const Signal dc(setAt + fx::audio::BLOCK_FRAMES, DC_LEVEL);
    ToneFilter tone;
    Signal output;
    for (size_t n = 0; n < setAt; ++n) output.push_back(tone.process(dc[n]));
    tone.set(TONE_AT_KNOB_MIN_HZ, FULL_AMOUNT);
    for (size_t n = setAt; n < dc.size(); ++n) output.push_back(tone.process(dc[n]));
    TEST_ASSERT_EQUAL_size_t(0, framesThatDiffer(output, dc, 0, setAt));
    TEST_ASSERT_TRUE_MESSAGE(std::fabs(output[setAt]) <= SETTLED_DC_LEFT, "the high-pass was not running");
}

// A new box starts at its first panel: the first setting is heard at once, not glided to.
void testANewFilterTakesItsFirstSettingAtOnce() {
    const Signal noise = fx::test::whiteNoise(fx::audio::BLOCK_FRAMES, FULL_SCALE, NOISE_SEED);
    const Signal output = throughTone(TONE_AT_KNOB_MAX_HZ, FULL_AMOUNT, noise);
    fx::dsp::Svf highpass;
    highpass.setCornerHz(TONE_AT_KNOB_MAX_HZ);
    Signal expected;
    for (float sample : noise) {
        highpass.process(sample);
        expected.push_back(highpass.highpass());
    }
    TEST_ASSERT_TRUE_MESSAGE(largestDifference(output, expected) <= REFERENCE_TOLERANCE, "not the high-pass at once");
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

// ---- Criterion 4: the corner rises with the setting and is at it.

void testTheCornerRisesWithTheSettingToTheHighest() {
    float previousHz = 0.0f;
    for (int step = 0; step <= CORNER_GRID_STEPS; ++step) {
        const float settingHz = cornerAt(static_cast<float>(step) / static_cast<float>(CORNER_GRID_STEPS));
        const float cornerHz = measuredCornerHz(settingHz);
        TEST_ASSERT_TRUE_MESSAGE(cornerHz > previousHz, "the corner did not rise with the setting");
        previousHz = cornerHz;
    }
    TEST_ASSERT_FLOAT_WITHIN(CORNER_AT_MAX_TOLERANCE * TONE_AT_KNOB_MAX_HZ, TONE_AT_KNOB_MAX_HZ, previousHz);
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
    const size_t arrivedAt = stepAt + framesFor(TONE_SMOOTHING_MS / static_cast<float>(MS_PER_SECOND));
    const size_t notYetAt =
        stepAt + framesFor(NOT_YET_SHARE_OF_THE_TIME * TONE_SMOOTHING_MS / static_cast<float>(MS_PER_SECOND));
    const float withinOnePercent = FIRST_STEP_ALLOWANCE * WITHIN_ONE_PERCENT * std::fabs(newOutput - oldOutput);
    TEST_ASSERT_TRUE_MESSAGE(std::fabs(output[arrivedAt] - newOutput) <= withinOnePercent,
                             "not within 1 % of the new output after the smoothing time");
    TEST_ASSERT_TRUE_MESSAGE(std::fabs(output[notYetAt] - newOutput) > withinOnePercent,
                             "within 1 % of the new output well before the smoothing time");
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
    const Signal noise = fullScaleNoise(REFERENCE_RUN_SECONDS);
    const RandomSettings settings(noise.size(), SETTINGS_SEED);
    const size_t moveEvery = blockBoundaryAt(REFERENCE_MOVE_EVERY_SECONDS);
    const auto settingAt = [&](size_t start) { return settings.at(start / moveEvery * moveEvery); };
    const Signal output = throughToneOver(noise, settingAt);
    const Signal onTheInterval = throughReference(fx::tone::TONE_COEFFICIENT_FRAMES, noise, settingAt);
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
    TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(output) <= TONE_PEAK_GAIN_BOUND * FULL_SCALE,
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
    TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(output) <= TONE_PEAK_GAIN_BOUND * FULL_SCALE,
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
    TEST_ASSERT_TRUE(fx::test::peak(output) <= TONE_PEAK_GAIN_BOUND * FULL_SCALE);
}

// ---- The resonance (2026-12-19): a peak at the corner, from the high-pass's Q rising from the Butterworth's to
// TONE_Q_AT_RESONANCE_PEAK; it never makes the filter less than flat at amount 0.

float resonantGainDb(float toneHz, float amount, float resonance, float frequencyHz) {
    const Signal input = fx::test::sine(framesFor(SINE_SECONDS), frequencyHz, FULL_SCALE);
    const Signal output = throughToneOver(input, [=](size_t) { return ToneSetting{toneHz, amount, resonance}; });
    return fx::test::gainDbAt(input, output, frequencyHz);
}

void testAtAmountZeroTheToneIsFlatWhateverTheResonance() {
    const Signal noise = fullScaleNoise(NOISE_SECONDS);
    for (float toneHz : SAMPLED_CORNERS_HZ) {
        const Signal output =
            throughToneOver(noise, [=](size_t) { return ToneSetting{toneHz, FLAT, FULL_RESONANCE}; });
        TEST_ASSERT_EQUAL_size_t(0, framesThatDiffer(output, noise, 0));
    }
}

void testWithResonanceZeroTheCornerIsStillMinusThreeDecibels() {
    for (float cornerHz : SAMPLED_CORNERS_HZ)
        TEST_ASSERT_FLOAT_WITHIN(CORNER_TOLERANCE_DB, CORNER_GAIN_DB,
                                 resonantGainDb(cornerHz, FULL_AMOUNT, 0.0f, cornerHz));
}

// At the corner the blend of the input and a high-pass of quality Q is sqrt((1 - a)^2 + (a Q)^2): about +3.9 dB at
// a = 0.7 and Q = 2.2; a few tenths of a dB either way for the window of the measurement.
void testResonanceRaisesTheCornerAboveTheInput() {
    for (float cornerHz : SAMPLED_CORNERS_HZ) {
        const float withResonance = resonantGainDb(cornerHz, RESONANT_AMOUNT, FULL_RESONANCE, cornerHz);
        const float without = resonantGainDb(cornerHz, RESONANT_AMOUNT, 0.0f, cornerHz);
        TEST_ASSERT_TRUE_MESSAGE(without <= NO_BOOST_TOLERANCE_DB, "the Butterworth blend boosted");
        TEST_ASSERT_TRUE_MESSAGE(withResonance >= RESONANT_BOOST_MIN_DB, "the resonance boosts too little");
        TEST_ASSERT_TRUE_MESSAGE(withResonance <= RESONANT_BOOST_MAX_DB, "the resonance boosts too much");
    }
}

void testResonanceLeavesTheFarAwayFrequenciesAlone() {
    for (float cornerHz : SAMPLED_CORNERS_HZ) {
        TEST_ASSERT_FLOAT_WITHIN(DECADE_ABOVE_TOLERANCE_DB, 0.0f,
                                 resonantGainDb(cornerHz, RESONANT_AMOUNT, FULL_RESONANCE, cornerHz * DECADE));
    }
}

// Out-of-range resonance is kept in 0..1; NaN is 0.
void testOutOfRangeResonanceIsKeptInRange() {
    const Signal noise = fullScaleNoise(NOISE_SECONDS);
    const auto through = [&](float resonance) {
        return throughToneOver(noise, [=](size_t) { return ToneSetting{MIDDLE_CORNER_HZ, RESONANT_AMOUNT, resonance}; });
    };
    assertSameOutput(through(0.0f), through(NAN_VALUE));
    assertSameOutput(through(0.0f), through(BELOW_RANGE_AMOUNT));
    assertSameOutput(through(FULL_RESONANCE), through(ABOVE_RANGE_AMOUNT));
    assertSameOutput(through(FULL_RESONANCE), through(INFINITE));
}

// Moving the resonance every block, with the corner, never makes the output non-finite or beyond the peak bound.
void testTheResonanceMovingEveryBlockKeepsTheOutputFinite() {
    const Signal noise = fullScaleNoise(NOISE_SECONDS);
    const Signal output = throughToneOver(noise, [](size_t start) {
        const size_t block = start / fx::audio::BLOCK_FRAMES;
        return ToneSetting{block % 2 == 0 ? TONE_AT_KNOB_MIN_HZ : TONE_AT_KNOB_MAX_HZ, RESONANT_AMOUNT,
                           block % 3 == 0 ? FULL_RESONANCE : 0.0f};
    });
    TEST_ASSERT_FALSE_MESSAGE(fx::test::containsNanOrInf(output), "NaN or Inf in the output");
    TEST_ASSERT_TRUE(fx::test::peak(output) <= TONE_PEAK_GAIN_BOUND * FULL_SCALE);
}
}  // namespace

void runToneFilterTests() {
    RUN_TEST(testAtAmountZeroTheToneIsFlatWhateverTheResonance);
    RUN_TEST(testWithResonanceZeroTheCornerIsStillMinusThreeDecibels);
    RUN_TEST(testResonanceRaisesTheCornerAboveTheInput);
    RUN_TEST(testResonanceLeavesTheFarAwayFrequenciesAlone);
    RUN_TEST(testOutOfRangeResonanceIsKeptInRange);
    RUN_TEST(testTheResonanceMovingEveryBlockKeepsTheOutputFinite);
    RUN_TEST(testAtAmountZeroTheToneReturnsItsInputExactly);
    RUN_TEST(testAtAmountZeroANegativeZeroStaysANegativeZero);
    RUN_TEST(testBeforeItsFirstSettingTheToneIsFlatAndAtTheLowestCorner);
    RUN_TEST(testANewFilterTakesItsFirstSettingAtOnce);
    RUN_TEST(testAtAmountZeroTheToneIsExactAgainAfterRunningAtAnyOtherSetting);
    RUN_TEST(testTheToneNeverBoosts);
    RUN_TEST(testAtAmountOneTheToneIsATwoPoleHighpassAtTheCorner);
    RUN_TEST(testTheCornerRisesWithTheSettingToTheHighest);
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
