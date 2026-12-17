#include <unity.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <optional>
#include <type_traits>
#include <vector>

#if defined(__GLIBC__)
#include <gnu/libc-version.h>
#endif

#include "analyzers.h"
#include "audio_signal.h"
#include "box_memory.h"
#include "click_detector.h"
#include "dsp/one_pole_lowpass.h"
#include "effects/fx_memory.h"
#include "effects/plate_reverb.h"
#include "failure_messages.h"
#include "fx_config.h"
#include "generators.h"
#include "instruments.h"
#include "tail_bounds.h"

using fx::effects::PlateReverb;
using fx::effects::REVERB_MEMORY_PIECE_FRAMES;
using fx::plate::PLATE_DECAY_AT_SPACE_MAX_S;
using fx::plate::PLATE_DECAY_AT_SPACE_MIN_S;
using fx::plate::PLATE_HIGH_CUT_HZ;
using fx::plate::PLATE_HIGH_CUT_OFF_HZ;
using fx::plate::PLATE_LONGEST_DECAY_S;
using fx::plate::PLATE_SHORTEST_DECAY_S;
using fx::test::Signal;

namespace {
constexpr float FULL_LEVEL = 1.0f;
constexpr float FULL_SCALE = 1.0f;
constexpr float DB_PER_AMPLITUDE_DECADE = 20.0f;
constexpr double DB_PER_AMPLITUDE_DECADE_DOUBLE = 20.0;
constexpr double DB_PER_ENERGY_DECADE = 10.0;
constexpr uint32_t NOISE_SEED = 41;
constexpr size_t GUARD_FRAMES = 1;
constexpr float GUARD_VALUE = 0.123f;
constexpr double SAMPLE_RATE_HZ = fx::test::SAMPLE_RATE_HZ_DOUBLE;
constexpr double MS_PER_SECOND = 1000.0;

float dbOf(double ratio) { return static_cast<float>(DB_PER_AMPLITUDE_DECADE_DOUBLE * std::log10(ratio)); }

size_t framesForMs(float ms) { return fx::test::framesFor(ms / static_cast<float>(MS_PER_SECOND)); }

// A plate on memory full of NaN, as memory handed over may hold anything.
struct PlateOnMemory {
    fx::test::ReverbMemory memory{std::numeric_limits<float>::quiet_NaN()};
    PlateReverb plate;

    explicit PlateOnMemory(float decaySeconds, float level = FULL_LEVEL, float highCutHz = PLATE_HIGH_CUT_HZ)
        : plate(memory.pieces(), highCutHz) {
        plate.set(level, decaySeconds);
    }
};

Signal throughPlate(PlateReverb& plate, const Signal& input) {
    Signal output;
    output.reserve(input.size());
    for (float sample : input) output.push_back(plate.process(sample));
    return output;
}

Signal responseTo(const Signal& input, float decaySeconds) {
    PlateOnMemory plate(decaySeconds);
    return throughPlate(plate.plate, input);
}

Signal impulseResponse(float decaySeconds, float seconds) {
    return responseTo(fx::test::impulse(fx::test::framesFor(seconds), 0), decaySeconds);
}

Signal fullScaleNoise(float seconds) {
    return fx::test::whiteNoise(fx::test::framesFor(seconds), FULL_SCALE, NOISE_SEED);
}

Signal followedBySilence(Signal input, float silenceSeconds) {
    input.resize(input.size() + fx::test::framesFor(silenceSeconds), 0.0f);
    return input;
}

// ---- 1. Wet only ----

constexpr float WET_ONLY_SECONDS = 0.1f;

void testThePlateGivesNothingBeforeTheShortestPath() {
    const Signal response = impulseResponse(PLATE_DECAY_AT_SPACE_MAX_S, WET_ONLY_SECONDS);
    const size_t first = PlateReverb::shortestPathFrames();
    for (size_t n = 0; n < first; ++n) {
        if (response[n] != 0.0f) fx::test::failWith("output at frame %zu, before the shortest path %zu", n, first);
    }
}

void testThePlateAnswersAtTheEndOfTheShortestPath() {
    const Signal response = impulseResponse(PLATE_DECAY_AT_SPACE_MAX_S, WET_ONLY_SECONDS);
    TEST_ASSERT_TRUE_MESSAGE(response[PlateReverb::shortestPathFrames()] != 0.0f,
                             "nothing at the end of the shortest path");
}

// ---- 2. The decay means seconds ----

constexpr float DECAY_BURST_SECONDS = 0.5f;
// The tail after the burst is measured for 6 s, or 2.4 times the setting when that is longer (12 s at 5 s), so it
// fades by the 60 dB the measurement needs with room to spare.
constexpr float SHORTEST_DECAY_RUN_SECONDS = 6.0f;
constexpr float DECAY_RUN_PER_SETTING = 2.4f;
constexpr float DECAY_SETTINGS_S[] = {PLATE_DECAY_AT_SPACE_MIN_S, 1.0f, PLATE_DECAY_AT_SPACE_MAX_S, 5.0f};
// The measured decay time against the setting. The decay gain gives the setting for the lows; the damping shortens the
// highs, and with them the broadband decay of white noise; at the short settings the allpasses' own ringing lengthens
// it a little. Measured 0.90, 1.04, 0.95 and 0.93 of the settings 0.55, 1, 1.9 and 5 s; the band leaves 0.1 either way.
constexpr float DECAY_SHARE_LOWEST = 0.8f;
constexpr float DECAY_SHARE_HIGHEST = 1.15f;
// The T14 panel test needs the top of SPACE within 25 % of the setting.
constexpr float DECAY_AT_SPACE_MAX_TOLERANCE = 0.25f;

// The decay time (T60, from the energy decay curve) of the tail after a burst of white noise.
std::optional<float> decayAfterNoise(float decaySeconds, float runSeconds) {
    const Signal output = responseTo(followedBySilence(fullScaleNoise(DECAY_BURST_SECONDS), runSeconds), decaySeconds);
    const size_t from = fx::test::framesFor(DECAY_BURST_SECONDS);
    return fx::test::decayTimeSeconds(fx::test::slice(output, from, output.size() - from));
}

float measuredDecay(float decaySeconds) {
    const float runSeconds = std::max(SHORTEST_DECAY_RUN_SECONDS, DECAY_RUN_PER_SETTING * decaySeconds);
    const std::optional<float> decay = decayAfterNoise(decaySeconds, runSeconds);
    TEST_ASSERT_TRUE_MESSAGE(decay.has_value(), "no decay time: the tail does not fade by 60 dB");
    return decay.value_or(0.0f);
}

void testTheMeasuredDecayTimeIsNearTheSetting() {
    for (float setting : DECAY_SETTINGS_S) {
        const float measured = measuredDecay(setting);
        if (measured < DECAY_SHARE_LOWEST * setting || measured > DECAY_SHARE_HIGHEST * setting) {
            fx::test::failWith("decay %.2f s measured %.3f s", static_cast<double>(setting),
                               static_cast<double>(measured));
        }
    }
}

void testTheDecayTimeAtTheTopOfSpaceIsWithinAQuarterOfTheSetting() {
    const float measured = measuredDecay(PLATE_DECAY_AT_SPACE_MAX_S);
    TEST_ASSERT_FLOAT_WITHIN(DECAY_AT_SPACE_MAX_TOLERANCE * PLATE_DECAY_AT_SPACE_MAX_S, PLATE_DECAY_AT_SPACE_MAX_S,
                             measured);
}

void testALongerDecaySettingGivesALongerTail() {
    float before = 0.0f;
    for (float setting : DECAY_SETTINGS_S) {
        const float measured = measuredDecay(setting);
        if (measured <= before) fx::test::failWith("decay %.2f s is not longer", static_cast<double>(setting));
        before = measured;
    }
}

// At the longest decay the tail still reaches the floor of the measurement: it is finite. 30 s holds the 60 dB fall.
constexpr float LONGEST_DECAY_RUN_SECONDS = 30.0f;

void testAtTheLongestDecayTheDecayTimeIsFinite() {
    const std::optional<float> decay = decayAfterNoise(PLATE_LONGEST_DECAY_S, LONGEST_DECAY_RUN_SECONDS);
    TEST_ASSERT_TRUE_MESSAGE(decay.has_value(), "the tail does not fade by 60 dB");
    TEST_ASSERT_TRUE(decay.value_or(0.0f) <= DECAY_SHARE_HIGHEST * PLATE_LONGEST_DECAY_S);
}

constexpr float STABILITY_NOISE_SECONDS = 2.0f;
constexpr float SILENCE_AFTER_NOISE_SECONDS = 3.0f;
constexpr float TAIL_WINDOW_SECONDS = 0.5f;
constexpr float TAIL_FALL_DB = 60.0f;
// Half the fall the longest decay the plate keeps gives between the first and the last window of the silence;
// damping only makes the fall faster.
constexpr float TAIL_FALL_SHARE = 0.5f;

// 2 s of noise, then silence. The silence's last window must be quieter than its first by at least half of what
// the longest kept decay would give over the time between them.
void assertFiniteAndDecayingAfterNoise(float decaySeconds) {
    const Signal input = followedBySilence(fullScaleNoise(STABILITY_NOISE_SECONDS), SILENCE_AFTER_NOISE_SECONDS);
    const Signal output = responseTo(input, decaySeconds);
    const size_t silenceStart = fx::test::framesFor(STABILITY_NOISE_SECONDS);

    TEST_ASSERT_FALSE(fx::test::containsNanOrInf(output));
    const size_t window = fx::test::framesFor(TAIL_WINDOW_SECONDS);
    const float firstRms = fx::test::rms(fx::test::slice(output, silenceStart, window));
    const float lastRms = fx::test::rms(fx::test::slice(output, output.size() - window, window));
    const float secondsBetween = SILENCE_AFTER_NOISE_SECONDS - TAIL_WINDOW_SECONDS;
    const float fallDb = TAIL_FALL_SHARE * TAIL_FALL_DB * secondsBetween / PLATE_LONGEST_DECAY_S;
    TEST_ASSERT_TRUE_MESSAGE(firstRms > 0.0f, "no tail");
    TEST_ASSERT_TRUE_MESSAGE(lastRms <= firstRms * std::pow(10.0f, -fallDb / DB_PER_AMPLITUDE_DECADE), "no decay");
}

void testTheLongestDecayGivesAStableDecayingTail() { assertFiniteAndDecayingAfterNoise(PLATE_LONGEST_DECAY_S); }

void testADecayTimeOfZeroOrBelowGivesAStableDecayingTail() {
    assertFiniteAndDecayingAfterNoise(0.0f);
    assertFiniteAndDecayingAfterNoise(-1.0f);
}

void testANanDecayTimeGivesAStableDecayingTail() {
    assertFiniteAndDecayingAfterNoise(std::numeric_limits<float>::quiet_NaN());
}

void testAnInfiniteDecayTimeGivesAStableDecayingTail() {
    assertFiniteAndDecayingAfterNoise(std::numeric_limits<float>::infinity());
}

// ---- 3. The tail gets dense ----

// The normalized echo density of Abel and Huang ("A simple, robust measure of reverberation echo density", AES 121st
// convention, 2006): in a window, the share of frames whose magnitude is above the window's RMS, divided by the share
// Gaussian noise has there, erfc(1 / sqrt 2). About 1 for a tail as dense as noise; single echoes give near 0 (in a
// window holding k equal echoes among N frames, k / N / 0.317).
constexpr double GAUSSIAN_SHARE_ABOVE_RMS = 0.31731050786291415;
// Abel and Huang's window, about 20 ms: long enough to hold many echoes of a dense tail, short against the decay.
constexpr float DENSITY_WINDOW_MS = 20.0f;
// The plate's tail is dense from here on (Griesinger's mixing time of a small room, about 100 ms, is the time an ear
// stops hearing single reflections).
constexpr float PLATE_DENSE_AFTER_MS = 100.0f;
// The windows checked: from PLATE_DENSE_AFTER_MS on, for this long (the tail at the shortest SPACE has fallen by
// about 45 dB by then).
constexpr float DENSITY_CHECKED_MS = 400.0f;
// Every checked window is at least this dense, nearer noise (1) than the rough plate's four combs (0.31 from 100 ms
// on): the plate measures 0.70 in its first windows after 100 ms and 0.8 to 1 later, at both ends of SPACE.
constexpr double ECHO_DENSITY_MIN = 0.6;

double echoDensity(const Signal& window) {
    const float level = fx::test::rms(window);
    size_t above = 0;
    for (float sample : window) {
        if (std::fabs(sample) > level) ++above;
    }
    return static_cast<double>(above) / static_cast<double>(window.size()) / GAUSSIAN_SHARE_ABOVE_RMS;
}

// The least dense window of the impulse response after PLATE_DENSE_AFTER_MS.
double leastEchoDensity(float decaySeconds) {
    const size_t from = framesForMs(PLATE_DENSE_AFTER_MS);
    const size_t until = from + framesForMs(DENSITY_CHECKED_MS);
    const float seconds = static_cast<float>(until) / static_cast<float>(SAMPLE_RATE_HZ);
    const Signal response = impulseResponse(decaySeconds, seconds);
    const size_t window = framesForMs(DENSITY_WINDOW_MS);
    double least = std::numeric_limits<double>::infinity();
    for (size_t start = from; start + window <= until; start += window) {
        least = std::min(least, echoDensity(fx::test::slice(response, start, window)));
    }
    return least;
}

void assertDenseTail(float decaySeconds) {
    const double least = leastEchoDensity(decaySeconds);
    if (least < ECHO_DENSITY_MIN) {
        fx::test::failWith("decay %.2f s: echo density %.3f", static_cast<double>(decaySeconds), least);
    }
}

void testAtTheShortestSpaceTheTailIsDenseAfterAHundredMilliseconds() { assertDenseTail(PLATE_DECAY_AT_SPACE_MIN_S); }

void testAtTheLongestSpaceTheTailIsDenseAfterAHundredMilliseconds() { assertDenseTail(PLATE_DECAY_AT_SPACE_MAX_S); }

// ---- 4. No DC build-up ----

constexpr float DC_INPUT = 0.1f;
constexpr float DC_SECONDS = 5.0f;
// The plate's gain for a steady DC input: 0 once settled, as its input high-pass passes no DC (without it the tank
// would hold DC at 1 / (1 - decay), up to 43 times PLATE_OUTPUT_GAIN). The step into the DC goes through as a pulse
// of a few milliseconds, which the plate answers like a click: measured 0.171 at both decays, with margin.
constexpr float PLATE_DC_GAIN_MAX = 0.25f;
// The mean of the output over the 5 s after a full-scale noise burst: the high-pass keeps the burst's own small mean
// out of the tank (measured 2e-6 at the longest SPACE, under 1e-6 at the longest decay), with margin.
constexpr float PLATE_DC_MAX = 2e-5f;
constexpr float DC_BURST_SECONDS = 0.3f;
constexpr float DC_DECAYS_S[] = {PLATE_DECAY_AT_SPACE_MAX_S, PLATE_LONGEST_DECAY_S};

void testASteadyDcInputGivesABoundedOutput() {
    for (float decay : DC_DECAYS_S) {
        const float outputPeak = fx::test::peak(responseTo(Signal(fx::test::framesFor(DC_SECONDS), DC_INPUT), decay));
        if (outputPeak > PLATE_DC_GAIN_MAX * DC_INPUT) {
            fx::test::failWith("decay %.2f s: DC gain %.3f", static_cast<double>(decay),
                               static_cast<double>(outputPeak / DC_INPUT));
        }
    }
}

void testAFullScaleNoiseBurstLeavesNoDcInTheTail() {
    for (float decay : DC_DECAYS_S) {
        const Signal output = responseTo(followedBySilence(fullScaleNoise(DC_BURST_SECONDS), DC_SECONDS), decay);
        const size_t from = fx::test::framesFor(DC_BURST_SECONDS);
        const float dc = std::fabs(fx::test::dcOffset(fx::test::slice(output, from, output.size() - from)));
        if (dc >= PLATE_DC_MAX) {
            fx::test::failWith("decay %.2f s: DC %.5f after the burst", static_cast<double>(decay),
                               static_cast<double>(dc));
        }
    }
}

// ---- 5. Exact-zero tails ----

constexpr float TAIL_NOISE_SECONDS = 2.0f;
// After the time limit the output must stay exactly 0 for this long.
constexpr float STAYS_SILENT_SECONDS = 2.0f;

// 2 s of full-scale noise, then silence: the last non-zero output comes before the bound (without its margin), and
// by the bound with its margin every cell of the buffer and the output are exactly 0 and the output stays 0 for 2 s
// more. Sample by sample, so the long decays need no signal of minutes in memory. No output sample is a denormal.
void assertTheTailEndsInExactZeros(float decaySeconds) {
    PlateOnMemory plate(decaySeconds);
    const Signal noise = fullScaleNoise(TAIL_NOISE_SECONDS);
    bool subnormal = fx::test::containsSubnormal(throughPlate(plate.plate, noise));
    const size_t bound = fx::test::plateFramesToExactZero(static_cast<double>(decaySeconds),
                                                          static_cast<double>(fx::test::peak(noise)));
    const size_t zeroFrom = fx::test::withTailMargin(bound);
    size_t lastNonZero = 0;
    for (size_t n = 1; n <= zeroFrom; ++n) {
        const float sample = plate.plate.process(0.0f);
        if (sample != 0.0f) lastNonZero = n;
        subnormal = subnormal || fx::test::containsSubnormal(Signal{sample});
    }

    TEST_ASSERT_TRUE_MESSAGE(lastNonZero > 0, "no tail");
    if (lastNonZero >= bound) fx::test::failWith("non-zero %zu frames after the noise, bound %zu", lastNonZero, bound);
    TEST_ASSERT_TRUE_MESSAGE(plate.memory.everyCellIs(0.0f), "a memory cell is not exactly 0");
    for (size_t n = 0; n < fx::test::framesFor(STAYS_SILENT_SECONDS); ++n) {
        TEST_ASSERT_TRUE_MESSAGE(plate.plate.process(0.0f) == 0.0f, "not exactly 0 after the time limit");
    }
    TEST_ASSERT_FALSE_MESSAGE(subnormal, "a subnormal output sample");
}

void testAtTheShortestSpaceTheTailEndsInExactZeros() { assertTheTailEndsInExactZeros(PLATE_DECAY_AT_SPACE_MIN_S); }

void testAtTheLongestSpaceTheTailEndsInExactZeros() { assertTheTailEndsInExactZeros(PLATE_DECAY_AT_SPACE_MAX_S); }

void testAtTheLongestDecayTheTailEndsInExactZeros() { assertTheTailEndsInExactZeros(PLATE_LONGEST_DECAY_S); }

// ---- 6. Stable under moving settings ----

constexpr float MOVING_SECONDS = 20.0f;
constexpr uint32_t MOVING_SEED = 43;
// The peak gain of a linear system for any input within a peak is the sum of the magnitudes of its impulse response
// (the l1 norm; e.g. Oppenheim and Schafer, Discrete-Time Signal Processing, BIBO stability). Provable: the frozen
// tank's loop is two branches each passing the decay gain once, so its gain per cycle is at most decay^2 < 1, and every
// allpass, the modulated ones at any delay too, has |H| <= 1 (a delay read between two frames is a convex mix of them,
// and (a - g) / (1 - g a) maps |a| <= 1 into itself), so the plate is stable at every setting. Measured, not proven:
// the l1 norm is largest at PLATE_LONGEST_DECAY_S, 233 there (the test below), and the settings and delays moving
// (decay and level between blocks, gains below 1; the modulation, 24 frames of thousands) keep the output within it. A
// bound for any input: noise peaks far lower.
constexpr float PLATE_PEAK_GAIN_MAX = 250.0f;
// What the 20 s run of full-scale noise with the settings jumping measures: 1.07 times the noise's peak, with margin.
constexpr float PLATE_NOISE_PEAK_GAIN_MAX = 2.0f;
// The l1 norm is summed until the impulse response has fallen this far: the rest adds under 0.1 %.
constexpr float L1_NORM_SECONDS = 50.0f;

// One random number per block, each in 0..1.
Signal randomShares(size_t count, uint32_t seed) {
    Signal shares = fx::test::whiteNoise(count, FULL_SCALE, seed);
    for (float& share : shares) share = 0.5f * (share + 1.0f);
    return shares;
}

// A decay time spread evenly on a log scale between the shortest and the longest, so short decays come up as often.
float decayAt(float share) {
    return PLATE_SHORTEST_DECAY_S * std::pow(PLATE_LONGEST_DECAY_S / PLATE_SHORTEST_DECAY_S, share);
}

// Full-scale noise through the plate with the decay and the level set at random every block.
Signal outputWithSettingsJumping(const Signal& noise) {
    const size_t block = fx::audio::BLOCK_FRAMES;
    const size_t blocks = noise.size() / block;
    const Signal decayShares = randomShares(blocks, MOVING_SEED);
    const Signal levels = randomShares(blocks, MOVING_SEED + 1);
    PlateOnMemory plate(PLATE_DECAY_AT_SPACE_MAX_S);
    Signal output;
    output.reserve(blocks * block);
    for (size_t b = 0; b < blocks; ++b) {
        plate.plate.set(levels[b], decayAt(decayShares[b]));
        for (size_t n = b * block; n < (b + 1) * block; ++n) output.push_back(plate.plate.process(noise[n]));
    }
    return output;
}

void testWithDecayAndLevelJumpingEveryBlockTheOutputStaysFinite() {
    const Signal output = outputWithSettingsJumping(fullScaleNoise(MOVING_SECONDS));
    TEST_ASSERT_TRUE(fx::test::peak(output) > 0.0f);
    TEST_ASSERT_FALSE(fx::test::containsNanOrInf(output));
    TEST_ASSERT_FALSE(fx::test::containsSubnormal(output));
}

void testWithDecayAndLevelJumpingEveryBlockTheOutputStaysUnderThePeakGainBound() {
    const Signal noise = fullScaleNoise(MOVING_SECONDS);
    TEST_ASSERT_TRUE(fx::test::peak(outputWithSettingsJumping(noise)) <= PLATE_PEAK_GAIN_MAX * fx::test::peak(noise));
}

void testWithDecayAndLevelJumpingEveryBlockNoiseStaysUnderItsMeasuredPeakGain() {
    const Signal noise = fullScaleNoise(MOVING_SECONDS);
    const float gain = fx::test::peak(outputWithSettingsJumping(noise)) / fx::test::peak(noise);
    if (gain > PLATE_NOISE_PEAK_GAIN_MAX) fx::test::failWith("peak gain %.2f", static_cast<double>(gain));
}

void testTheImpulseResponseAtTheLongestDecaySumsInMagnitudeToBelowThePeakGainBound() {
    PlateOnMemory plate(PLATE_LONGEST_DECAY_S);
    double sum = std::fabs(static_cast<double>(plate.plate.process(FULL_SCALE)));
    for (size_t n = 1; n < fx::test::framesFor(L1_NORM_SECONDS); ++n) {
        sum += std::fabs(static_cast<double>(plate.plate.process(0.0f)));
    }
    if (sum > static_cast<double>(PLATE_PEAK_GAIN_MAX)) fx::test::failWith("l1 norm %.1f", sum);
}

// ---- 7. The tank's loop gain per cycle ----

// A decay time is a fall of 60 dB: 3 decades of amplitude.
constexpr double DECAY_DECADES = -3.0;
// From 1 s up: below it, the modulated allpasses' own ringing (0.7 per 1369 frames, about 72 dB a cycle) and the
// frequencies they delay longest outlast the decay gain's fall.
constexpr float CYCLE_DECAYS_S[] = {1.0f, PLATE_DECAY_AT_SPACE_MAX_S, 3.0f, 5.0f, 10.0f, PLATE_LONGEST_DECAY_S};
// The output is low-passed here before its energy is taken, so the damping (under 0.03 dB a pass below this) and the
// interpolation of the modulated allpasses take nothing off what is measured: the fall is the decay gain's.
constexpr float CYCLE_LOWPASS_HZ = 1000.0f;
// The cycles measured, after the first (which holds the input diffusion and the first pass).
constexpr size_t FIRST_MEASURED_CYCLE = 1;
constexpr size_t MEASURED_CYCLES = 2;
// The allpasses spread a pass over time (their group delay differs from their length by frequency), so a window of one
// cycle holds parts of the next and the one before: the fall per window is near decay^2 (measured within 12 % of it),
// within this share. A branch with another feedback than the other moves the fall by half or more: decay instead of
// decay^2 per cycle is half the fall in dB, decay^3 one and a half times it.
constexpr float CYCLE_FALL_TOLERANCE_SHARE = 0.2f;

// The fall per cycle the decay gain gives: decay^2 = 10^(-3 L_cycle / (fs T60)), in dB.
float expectedCycleFallDb(float decaySeconds) {
    return static_cast<float>(DECAY_DECADES * DB_PER_AMPLITUDE_DECADE_DOUBLE *
                              static_cast<double>(PlateReverb::tankCycleFrames()) /
                              (SAMPLE_RATE_HZ * static_cast<double>(decaySeconds)));
}

double energyOf(const Signal& signal) {
    double sum = 0.0;
    for (float sample : signal) sum += static_cast<double>(sample) * static_cast<double>(sample);
    return sum;
}

void testTheImpulseResponseFallsByTheDecayGainPerTankCycle() {
    const size_t cycle = PlateReverb::tankCycleFrames();
    const size_t frames = (FIRST_MEASURED_CYCLE + MEASURED_CYCLES + 1) * cycle;
    for (float decay : CYCLE_DECAYS_S) {
        const Signal response = fx::test::lowpassed(
            impulseResponse(decay, static_cast<float>(frames) / static_cast<float>(SAMPLE_RATE_HZ)), CYCLE_LOWPASS_HZ);
        for (size_t c = FIRST_MEASURED_CYCLE; c < FIRST_MEASURED_CYCLE + MEASURED_CYCLES; ++c) {
            const double before = energyOf(fx::test::slice(response, c * cycle, cycle));
            const double after = energyOf(fx::test::slice(response, (c + 1) * cycle, cycle));
            const float fallDb = static_cast<float>(DB_PER_ENERGY_DECADE * std::log10(after / before));
            const float expected = expectedCycleFallDb(decay);
            if (std::fabs(fallDb - expected) > CYCLE_FALL_TOLERANCE_SHARE * std::fabs(expected)) {
                fx::test::failWith("decay %.2f s, cycle %zu: %.2f dB, expected %.2f", static_cast<double>(decay), c,
                                   static_cast<double>(fallDb), static_cast<double>(expected));
            }
            TEST_ASSERT_TRUE_MESSAGE(fallDb < 0.0f, "a cycle does not fall");
        }
    }
}

// The tail bound's fall is an estimate (tail_bounds.h): every early cycle of the impulse response, at both ends of
// SPACE and at the longest decay, falls at least as fast as the bound assumes. Measured: 65 to 73 dB a cycle at 0.55 s
// against the bound's 41, 21 to 23 dB at 1.9 s against 10.7, 2.7 to 3.6 dB at 20 s against 0.95. Broadband energy
// cannot see the slowest modes near DC: test_tail_bounds checks the bound against a reference tank for those.
constexpr float BOUND_DECAYS_S[] = {PLATE_DECAY_AT_SPACE_MIN_S, PLATE_DECAY_AT_SPACE_MAX_S, PLATE_LONGEST_DECAY_S};
constexpr size_t BOUND_MEASURED_CYCLES = 3;

void testEveryEarlyTankCycleFallsAtLeastAsFastAsTheTailBoundAssumes() {
    const size_t cycle = PlateReverb::tankCycleFrames();
    const size_t frames = (FIRST_MEASURED_CYCLE + BOUND_MEASURED_CYCLES + 1) * cycle;
    for (float decay : BOUND_DECAYS_S) {
        const Signal response = impulseResponse(decay, static_cast<float>(frames) / static_cast<float>(SAMPLE_RATE_HZ));
        const double boundDb = DB_PER_AMPLITUDE_DECADE_DOUBLE * static_cast<double>(cycle) *
                               std::log10(fx::test::plateTankFallPerFrame(static_cast<double>(decay)));
        for (size_t c = FIRST_MEASURED_CYCLE; c < FIRST_MEASURED_CYCLE + BOUND_MEASURED_CYCLES; ++c) {
            const double before = energyOf(fx::test::slice(response, c * cycle, cycle));
            const double after = energyOf(fx::test::slice(response, (c + 1) * cycle, cycle));
            const double fallDb = DB_PER_ENERGY_DECADE * std::log10(after / before);
            if (!(fallDb <= boundDb)) {
                fx::test::failWith("decay %.2f s, cycle %zu: %.2f dB, the bound assumes %.2f",
                                   static_cast<double>(decay), c, fallDb, boundDb);
            }
        }
    }
}

// ---- 8. Level ----

constexpr float NOISE_RMS = 0.1f;
// Uniform noise of peak a has an RMS of a / sqrt 3.
constexpr float UNIFORM_PEAK_PER_RMS = 1.7320508f;
constexpr float LEVEL_SETTLE_SECONDS = 3.0f;
constexpr float LEVEL_MEASURED_SECONDS = 2.0f;
// The plate's own level for steady noise at the top of SPACE, with the high-cut off (T15a's figures, makeup 0.18):
// measured -7.8 dB, below -6 dB, so a vowel or melodica note peaking at the CLIP threshold (-3 dBFS) peaks about at the
// output clip's knee or under it (median 0.60 over 98..784 Hz, knee 0.6, against 0.74 at -6 dB), and above -10 dB, so
// the reverb still sits near the voice. As shipped, with the high-cut at 6 kHz, white noise comes out at about -12 dB:
// it has most of its power above the corner, a voice or a melodica little (a 220 Hz vowel at -3 dBFS peaks at 0.56).
constexpr float PLATE_NOISE_GAIN_MIN_DB = -10.0f;
constexpr float PLATE_NOISE_GAIN_MAX_DB = -6.0f;
// Steady sines from 50 Hz to 10 kHz, six to the octave.
constexpr float SINE_LOWEST_HZ = 50.0f;
constexpr float SINE_HIGHEST_HZ = 10000.0f;
constexpr float SINE_STEPS_PER_OCTAVE = 6.0f;
constexpr float SINE_LEVEL = 0.1f;
constexpr float SINE_SETTLE_SECONDS = 2.5f;
constexpr float SINE_MEASURED_SECONDS = 0.5f;
// The most a steady sine gains through the plate at the top of SPACE: about +0.4 dB at the loudest by a fine sweep,
// +-0.5 dB depending on the grid's start and the window (1/400 octave: +0.42 dB at 1011 Hz; the six steps per octave
// here find less), with margin. A reverb's gain for
// single frequencies swings by about 8 dB around its noise gain, so holding this at -1.4 dB, where a -3 dBFS sine
// (0.71) stays under the knee (0.6), would leave noise near -10 dB.
constexpr float PLATE_SINE_GAIN_MAX_DB = 1.5f;

float steadyGainDb(const Signal& input) {
    PlateOnMemory plate(PLATE_DECAY_AT_SPACE_MAX_S, FULL_LEVEL, PLATE_HIGH_CUT_OFF_HZ);
    const Signal output = throughPlate(plate.plate, input);
    const size_t from = input.size() - fx::test::framesFor(LEVEL_MEASURED_SECONDS);
    const size_t frames = input.size() - from;
    return dbOf(static_cast<double>(fx::test::rms(fx::test::slice(output, from, frames))) /
                static_cast<double>(fx::test::rms(fx::test::slice(input, from, frames))));
}

void testForSteadyNoiseThePlateIsNearTheInputLevel() {
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(LEVEL_SETTLE_SECONDS + LEVEL_MEASURED_SECONDS),
                                              UNIFORM_PEAK_PER_RMS * NOISE_RMS, NOISE_SEED);
    const float gainDb = steadyGainDb(noise);
    if (gainDb < PLATE_NOISE_GAIN_MIN_DB || gainDb > PLATE_NOISE_GAIN_MAX_DB) {
        fx::test::failWith("noise gain %.2f dB", static_cast<double>(gainDb));
    }
}

void testNoSteadySineGainsMoreThanTheLimit() {
    float loudestDb = -std::numeric_limits<float>::infinity();
    float loudestHz = 0.0f;
    const size_t settle = fx::test::framesFor(SINE_SETTLE_SECONDS);
    const size_t measured = fx::test::framesFor(SINE_MEASURED_SECONDS);
    for (float hz = SINE_LOWEST_HZ; hz <= SINE_HIGHEST_HZ; hz *= std::exp2(1.0f / SINE_STEPS_PER_OCTAVE)) {
        const Signal input = fx::test::sine(settle + measured, hz, SINE_LEVEL);
        const Signal output = responseTo(input, PLATE_DECAY_AT_SPACE_MAX_S);
        const float gainDb = dbOf(static_cast<double>(fx::test::rms(fx::test::slice(output, settle, measured))) /
                                  static_cast<double>(fx::test::rms(fx::test::slice(input, settle, measured))));
        if (gainDb > loudestDb) {
            loudestDb = gainDb;
            loudestHz = hz;
        }
    }
    if (loudestDb > PLATE_SINE_GAIN_MAX_DB) {
        fx::test::failWith("%.0f Hz gains %.2f dB", static_cast<double>(loudestHz), static_cast<double>(loudestDb));
    }
}

// ---- Memory ----

constexpr size_t ONE_FRAME = 1;

// The plate's pieces of `frames` each, every one between guard frames, all cells GUARD_VALUE.
class GuardedPieces {
 public:
    explicit GuardedPieces(const std::array<size_t, PlateReverb::MEMORY_PIECES>& frames) {
        for (size_t piece = 0; piece < PlateReverb::MEMORY_PIECES; ++piece) {
            cells_[piece].assign(GUARD_FRAMES + frames[piece] + GUARD_FRAMES, GUARD_VALUE);
        }
    }

    PlateReverb::Memory pieces() {
        PlateReverb::Memory memory{};
        for (size_t piece = 0; piece < PlateReverb::MEMORY_PIECES; ++piece) {
            memory[piece] = {cells_[piece].data() + GUARD_FRAMES, cells_[piece].size() - 2 * GUARD_FRAMES};
        }
        return memory;
    }

    bool guardsUntouched() const {
        for (const std::vector<float>& cells : cells_) {
            if (cells.front() != GUARD_VALUE || cells.back() != GUARD_VALUE) return false;
        }
        return true;
    }

    bool everyCellUntouched() const {
        for (const std::vector<float>& cells : cells_) {
            for (float cell : cells) {
                if (cell != GUARD_VALUE) return false;
            }
        }
        return true;
    }

 private:
    std::array<std::vector<float>, PlateReverb::MEMORY_PIECES> cells_;
};

// The frames each piece needs, with one piece a frame short.
std::array<size_t, PlateReverb::MEMORY_PIECES> withAPieceOneFrameShort(size_t shortPiece) {
    std::array<size_t, PlateReverb::MEMORY_PIECES> frames = REVERB_MEMORY_PIECE_FRAMES;
    frames[shortPiece] -= ONE_FRAME;
    return frames;
}

Signal noiseThroughPlateOn(const PlateReverb::Memory& memory) {
    PlateReverb plate(memory);
    plate.set(FULL_LEVEL, PLATE_DECAY_AT_SPACE_MAX_S);
    return throughPlate(plate, fullScaleNoise(STABILITY_NOISE_SECONDS));
}

void assertSilent(const Signal& output) {
    for (float sample : output) TEST_ASSERT_TRUE_MESSAGE(sample == 0.0f, "not exactly 0");
}

void testThePlateWritesOnlyInsideItsMemoryPieces() {
    GuardedPieces memory(REVERB_MEMORY_PIECE_FRAMES);
    TEST_ASSERT_TRUE(fx::test::peak(noiseThroughPlateOn(memory.pieces())) > 0.0f);
    TEST_ASSERT_TRUE_MESSAGE(memory.guardsUntouched(), "a guard frame was written");
}

void testWithAPieceOneFrameShortThePlateIsSilent() {
    for (size_t piece = 0; piece < PlateReverb::MEMORY_PIECES; ++piece) {
        GuardedPieces memory(withAPieceOneFrameShort(piece));
        assertSilent(noiseThroughPlateOn(memory.pieces()));
    }
}

void testWithAPieceOneFrameShortThePlateLeavesEveryPieceAlone() {
    for (size_t piece = 0; piece < PlateReverb::MEMORY_PIECES; ++piece) {
        GuardedPieces memory(withAPieceOneFrameShort(piece));
        noiseThroughPlateOn(memory.pieces());
        if (!memory.everyCellUntouched()) fx::test::failWith("piece %zu short: a cell was written", piece);
    }
}

void testWithNoMemoryThePlateIsSilent() { assertSilent(noiseThroughPlateOn(PlateReverb::Memory{})); }

// A piece without a buffer, though its frame count is enough.
void testWithAPieceMissingThePlateIsSilent() {
    for (size_t piece = 0; piece < PlateReverb::MEMORY_PIECES; ++piece) {
        GuardedPieces memory(REVERB_MEMORY_PIECE_FRAMES);
        PlateReverb::Memory pieces = memory.pieces();
        pieces[piece].buffer = nullptr;
        assertSilent(noiseThroughPlateOn(pieces));
    }
}

void testFullScaleNoiseGivesNoNanOrInf() {
    const Signal output = responseTo(fullScaleNoise(STABILITY_NOISE_SECONDS), PLATE_DECAY_AT_SPACE_MAX_S);
    TEST_ASSERT_TRUE(fx::test::peak(output) > 0.0f);
    TEST_ASSERT_FALSE(fx::test::containsNanOrInf(output));
}

constexpr float HALF_LEVEL = 0.5f;

void testTheLevelScalesTheOutput() {
    const Signal noise = fullScaleNoise(STABILITY_NOISE_SECONDS);
    PlateOnMemory full(PLATE_DECAY_AT_SPACE_MAX_S, FULL_LEVEL);
    PlateOnMemory half(PLATE_DECAY_AT_SPACE_MAX_S, HALF_LEVEL);
    const Signal atFull = throughPlate(full.plate, noise);
    const Signal atHalf = throughPlate(half.plate, noise);
    size_t differences = 0;
    for (size_t n = 0; n < noise.size(); ++n) {
        if (atHalf[n] != HALF_LEVEL * atFull[n]) ++differences;
    }
    TEST_ASSERT_TRUE(fx::test::peak(atFull) > 0.0f);
    TEST_ASSERT_EQUAL_size_t(0, differences);
}

// ---- T15b: the settings glide ----

constexpr size_t BLOCK = fx::audio::BLOCK_FRAMES;
constexpr float SILENT = 0.0f;
constexpr float GLIDE_SETTLE_SECONDS = 3.0f;
constexpr float GLIDE_OBSERVED_SECONDS = 1.0f;
// Frames whose reference output is this small are skipped: their ratio would be mostly rounding.
constexpr float RATIO_REFERENCE_MIN = 1e-4f;
constexpr double WITHIN_ONE_PERCENT = 0.99;
// The level arrives within a block of SPACE_SMOOTHING_MS either way: the panel's timing.
constexpr size_t ARRIVAL_TOLERANCE_BLOCKS = 1;
// A glide never passes its target: the level stays at or under it, up to a float rounding of the products.
constexpr double OVERSHOOT_MAX_SHARE = 1e-6;
// In the first block after a step the level moves by at most this share of the step. The S-curve starts flat, x^2 / 2
// after x time constants of a stage: 0.4 % after a block at 100 ms. A one-pole of the same time would move 6.5 %.
constexpr double FIRST_BLOCK_MAX_SHARE = 0.01;

size_t blockStartAtOrAfter(size_t frame) { return (frame + BLOCK - 1) / BLOCK * BLOCK; }

size_t smoothingFrames() { return framesForMs(fx::plate::SPACE_SMOOTHING_MS); }

// The level of a plate whose level steps from 0 to 1 at a block start after the plate has settled, frame by frame from
// the step: its output over that of a plate held at 1, which is otherwise the same plate (the level only scales the
// output). NaN where the reference is too small to divide by.
std::vector<double> levelFromTheStep() {
    const size_t step = blockStartAtOrAfter(fx::test::framesFor(GLIDE_SETTLE_SECONDS));
    const size_t frames = step + fx::test::framesFor(GLIDE_OBSERVED_SECONDS);
    const Signal noise = fx::test::whiteNoise(frames, UNIFORM_PEAK_PER_RMS * NOISE_RMS, NOISE_SEED);
    PlateOnMemory held(PLATE_DECAY_AT_SPACE_MAX_S, FULL_LEVEL);
    PlateOnMemory stepped(PLATE_DECAY_AT_SPACE_MAX_S, SILENT);
    std::vector<double> levels;
    for (size_t n = 0; n < frames; ++n) {
        if (n % BLOCK == 0) {
            held.plate.set(FULL_LEVEL, PLATE_DECAY_AT_SPACE_MAX_S);
            stepped.plate.set(n >= step ? FULL_LEVEL : SILENT, PLATE_DECAY_AT_SPACE_MAX_S);
        }
        const float reference = held.plate.process(noise[n]);
        const float output = stepped.plate.process(noise[n]);
        if (n < step) continue;
        levels.push_back(std::fabs(reference) < RATIO_REFERENCE_MIN
                             ? std::numeric_limits<double>::quiet_NaN()
                             : static_cast<double>(output) / static_cast<double>(reference));
    }
    return levels;
}

void testALevelStepComesWithinOnePercentInTheSmoothingTime() {
    const std::vector<double> levels = levelFromTheStep();
    std::optional<size_t> arrival;
    for (size_t n = 0; n < levels.size() && !arrival; ++n) {
        if (!std::isnan(levels[n]) && levels[n] >= WITHIN_ONE_PERCENT) arrival = n;
    }
    TEST_ASSERT_TRUE_MESSAGE(arrival.has_value(), "the level never comes within 1 %");
    const size_t tolerance = ARRIVAL_TOLERANCE_BLOCKS * BLOCK;
    if (*arrival + tolerance < smoothingFrames() || *arrival > smoothingFrames() + tolerance) {
        fx::test::failWith("within 1 %% after %zu frames, SPACE_SMOOTHING_MS is %zu", *arrival, smoothingFrames());
    }
}

void testALevelStepNeverPassesItsTarget() {
    double highest = 0.0;
    for (double level : levelFromTheStep()) {
        if (!std::isnan(level)) highest = std::max(highest, level);
    }
    if (highest > 1.0 + OVERSHOOT_MAX_SHARE) fx::test::failWith("the level passes its target: %.7f", highest);
}

void testALevelStepBarelyMovesInItsFirstBlock() {
    const std::vector<double> levels = levelFromTheStep();
    double highest = 0.0;
    for (size_t n = 0; n < BLOCK; ++n) {
        if (!std::isnan(levels[n])) highest = std::max(highest, levels[n]);
    }
    if (highest > FIRST_BLOCK_MAX_SHARE) fx::test::failWith("level %.4f in the first block after the step", highest);
}

// The two-stage glide of the level from 1 is exact 0 once its second stage is flushed: a stage of tau = T / 6.64 (T
// the time to 1 %) is below EXACT_ZERO_BELOW after ln(1e15) = 34.5 tau, the second about 4 tau later: 5.8 T. Then
// the output is exact zeros (or -0) whatever the tank holds.
constexpr float LEVEL_AT_EXACT_ZERO_PER_SMOOTHING_TIME = 6.5f;

void testALevelGlidingToZeroGivesExactZerosWhileTheVoiceGoesOn() {
    const size_t step = blockStartAtOrAfter(fx::test::framesFor(GLIDE_SETTLE_SECONDS));
    const size_t silentFrom = step + static_cast<size_t>(LEVEL_AT_EXACT_ZERO_PER_SMOOTHING_TIME *
                                                         static_cast<float>(smoothingFrames()));
    const size_t frames = silentFrom + fx::test::framesFor(GLIDE_OBSERVED_SECONDS);
    const Signal noise = fullScaleNoise(static_cast<float>(frames) / static_cast<float>(SAMPLE_RATE_HZ));
    PlateOnMemory plate(PLATE_DECAY_AT_SPACE_MAX_S);
    for (size_t n = 0; n < noise.size(); ++n) {
        if (n % BLOCK == 0) plate.plate.set(n >= step ? SILENT : FULL_LEVEL, PLATE_DECAY_AT_SPACE_MAX_S);
        const float output = plate.plate.process(noise[n]);
        if (n >= silentFrom && output != 0.0f) fx::test::failWith("not 0 %zu frames after the step", n - step);
    }
}

// SPACE turned to 0 as the voice stops: the level's glide and the tail both end, in exact zeros, within the smoothing
// time and the plate's tail bound after it.
void testALevelGlidingToZeroAsTheVoiceStopsEndsInExactZerosWithinTheTailBound() {
    const Signal noise = fullScaleNoise(TAIL_NOISE_SECONDS);
    const size_t step = blockStartAtOrAfter(noise.size());
    const size_t bound = smoothingFrames() + fx::test::withTailMargin(fx::test::plateFramesToExactZero(
                                                 static_cast<double>(PLATE_DECAY_AT_SPACE_MAX_S),
                                                 static_cast<double>(fx::test::peak(noise))));
    PlateOnMemory plate(PLATE_DECAY_AT_SPACE_MAX_S);
    size_t lastNonZero = 0;
    for (size_t n = 0; n < step + bound + fx::test::framesFor(STAYS_SILENT_SECONDS); ++n) {
        if (n % BLOCK == 0) plate.plate.set(n >= step ? SILENT : FULL_LEVEL, PLATE_DECAY_AT_SPACE_MAX_S);
        if (plate.plate.process(n < noise.size() ? noise[n] : 0.0f) != 0.0f) lastNonZero = n;
    }
    TEST_ASSERT_TRUE_MESSAGE(lastNonZero >= step, "silent at once: no glide");
    if (lastNonZero >= step + bound) {
        fx::test::failWith("not 0 %zu frames after the step, bound %zu", lastNonZero - step, bound);
    }
}

// The decay glides from `fromSeconds` to `toSeconds` from the block where full-scale noise stops: the glide never
// passes its target, so the tail ends within the bound of the longer decay, as assertTheTailEndsInExactZeros checks
// for a held decay: the last non-zero output before the bound, and from the bound with its margin every cell of the
// memory and the output exactly 0, for 2 s more. No output sample is a denormal.
void assertAGlidingDecaysTailEndsInExactZeros(float fromSeconds, float toSeconds) {
    PlateOnMemory plate(fromSeconds);
    const Signal noise = fullScaleNoise(TAIL_NOISE_SECONDS);
    const size_t glideFrom = noise.size() / BLOCK * BLOCK;
    const size_t bound = fx::test::plateFramesToExactZero(static_cast<double>(std::max(fromSeconds, toSeconds)),
                                                          static_cast<double>(fx::test::peak(noise)));
    const size_t zeroFrom = noise.size() + fx::test::withTailMargin(bound);
    size_t lastNonZero = 0;
    bool subnormal = false;
    for (size_t n = 0; n < zeroFrom + fx::test::framesFor(STAYS_SILENT_SECONDS); ++n) {
        if (n % BLOCK == 0) plate.plate.set(FULL_LEVEL, n >= glideFrom ? toSeconds : fromSeconds);
        const float output = plate.plate.process(n < noise.size() ? noise[n] : 0.0f);
        subnormal = subnormal || fx::test::containsSubnormal(Signal{output});
        if (output != 0.0f) lastNonZero = n;
        if (n == zeroFrom) TEST_ASSERT_TRUE_MESSAGE(plate.memory.everyCellIs(0.0f), "a memory cell is not exactly 0");
    }

    TEST_ASSERT_TRUE_MESSAGE(lastNonZero >= noise.size(), "no tail");
    if (lastNonZero >= noise.size() + bound) {
        fx::test::failWith("decay %.2f to %.2f s: non-zero %zu frames after the noise, bound %zu",
                           static_cast<double>(fromSeconds), static_cast<double>(toSeconds),
                           lastNonZero - noise.size(), bound);
    }
    TEST_ASSERT_FALSE_MESSAGE(subnormal, "a subnormal output sample");
}

void testADecayGlidingUpAsTheNoiseStopsEndsInExactZerosWithinTheLongerDecaysBound() {
    assertAGlidingDecaysTailEndsInExactZeros(PLATE_DECAY_AT_SPACE_MIN_S, PLATE_DECAY_AT_SPACE_MAX_S);
}

void testADecayGlidingDownAsTheNoiseStopsEndsInExactZerosWithinTheLongerDecaysBound() {
    assertAGlidingDecaysTailEndsInExactZeros(PLATE_DECAY_AT_SPACE_MAX_S, PLATE_DECAY_AT_SPACE_MIN_S);
}

// A decay step in a tail is judged on a tone, not on noise: the click detector needs the highest frequency it may
// expect, and the envelope of a noise tail hides even an instant step of the decay (its window-to-window rises of 1.4
// to 2.7 dB with the T15a jump are those of a tail held at either decay).
constexpr float DECAY_STEP_TONE_HZ = 220.0f;
constexpr float DECAY_STEP_TONE_LEVEL = 0.5f;
constexpr float DECAY_STEP_BURST_SECONDS = 0.5f;
constexpr float DECAY_STEP_FADE_SECONDS = 0.05f;
// Mid-tail: the burst's tail has fallen by about 10 dB at the shortest SPACE.
constexpr float DECAY_STEP_AFTER_BURST_SECONDS = 0.1f;
constexpr float DECAY_STEP_RUN_SECONDS = 1.5f;

// A tone burst into the plate, the decay jumping at a block start mid-tail; the tail from the burst's end.
Signal tailWithADecayStep(float fromSeconds, float toSeconds) {
    const size_t burst = fx::test::framesFor(DECAY_STEP_BURST_SECONDS);
    const size_t step = blockStartAtOrAfter(burst + fx::test::framesFor(DECAY_STEP_AFTER_BURST_SECONDS));
    const size_t frames = step + fx::test::framesFor(DECAY_STEP_RUN_SECONDS);
    const Signal input = fx::test::sineBurst(frames, DECAY_STEP_TONE_HZ, DECAY_STEP_TONE_LEVEL, 0, burst,
                                             fx::test::framesFor(DECAY_STEP_FADE_SECONDS));
    PlateOnMemory plate(fromSeconds);
    Signal output;
    output.reserve(frames);
    for (size_t n = 0; n < frames; ++n) {
        if (n % BLOCK == 0) plate.plate.set(FULL_LEVEL, n >= step ? toSeconds : fromSeconds);
        output.push_back(plate.plate.process(input[n]));
    }
    return fx::test::slice(output, burst, frames - burst);
}

void assertNoClickInTheTail(float fromSeconds, float toSeconds) {
    const fx::test::ClickReport report = fx::test::detectClicks(
        tailWithADecayStep(fromSeconds, toSeconds), DECAY_STEP_TONE_HZ * fx::test::CLICK_FMAX_PER_TONE);
    if (report.found) {
        fx::test::failWith("decay %.2f to %.2f s: click at frame %zu of the tail, ratio %.2f",
                           static_cast<double>(fromSeconds), static_cast<double>(toSeconds), report.firstFrame,
                           static_cast<double>(report.worstRatio));
    }
}

void testTheDecayStepsUpMidTailWithoutAClick() {
    assertNoClickInTheTail(PLATE_DECAY_AT_SPACE_MIN_S, PLATE_DECAY_AT_SPACE_MAX_S);
}

void testTheDecayStepsDownMidTailWithoutAClick() {
    assertNoClickInTheTail(PLATE_DECAY_AT_SPACE_MAX_S, PLATE_DECAY_AT_SPACE_MIN_S);
}

// After the glide: far longer than SPACE_SMOOTHING_MS, so the decay sits at its new setting.
constexpr float AFTER_GLIDE_SECONDS = 1.0f;

// The plate set to `fromSeconds`, then gliding to `toSeconds` over silence, then the decay of a noise burst's tail.
float measuredDecayAfterAGlide(float fromSeconds, float toSeconds) {
    const float runSeconds = std::max(SHORTEST_DECAY_RUN_SECONDS, DECAY_RUN_PER_SETTING * toSeconds);
    const size_t glide = blockStartAtOrAfter(fx::test::framesFor(AFTER_GLIDE_SECONDS));
    Signal input(glide, 0.0f);
    const Signal burst = followedBySilence(fullScaleNoise(DECAY_BURST_SECONDS), runSeconds);
    input.insert(input.end(), burst.begin(), burst.end());
    PlateOnMemory plate(fromSeconds);
    Signal output;
    output.reserve(input.size());
    for (size_t n = 0; n < input.size(); ++n) {
        if (n % BLOCK == 0) plate.plate.set(FULL_LEVEL, toSeconds);
        output.push_back(plate.plate.process(input[n]));
    }
    const size_t from = glide + fx::test::framesFor(DECAY_BURST_SECONDS);
    const std::optional<float> decay = fx::test::decayTimeSeconds(fx::test::slice(output, from, output.size() - from));
    TEST_ASSERT_TRUE_MESSAGE(decay.has_value(), "no decay time: the tail does not fade by 60 dB");
    return decay.value_or(0.0f);
}

void testAfterADecayGlideTheMeasuredDecayTimeIsNearTheNewSetting() {
    const float pairs[][2] = {{PLATE_DECAY_AT_SPACE_MIN_S, PLATE_DECAY_AT_SPACE_MAX_S},
                              {PLATE_DECAY_AT_SPACE_MAX_S, PLATE_DECAY_AT_SPACE_MIN_S}};
    for (const auto& pair : pairs) {
        const float measured = measuredDecayAfterAGlide(pair[0], pair[1]);
        if (measured < DECAY_SHARE_LOWEST * pair[1] || measured > DECAY_SHARE_HIGHEST * pair[1]) {
            fx::test::failWith("decay %.2f to %.2f s measured %.3f s", static_cast<double>(pair[0]),
                               static_cast<double>(pair[1]), static_cast<double>(measured));
        }
    }
}

// A plate whose settings have been held for this long, for comparison with a new one.
constexpr float HELD_BEFORE_SECONDS = 1.0f;
// The held plate's level glided too if the first setting were not taken at once; a glide sits within a few float
// roundings of its target, a level still gliding in from 0 is far from it.
constexpr float FIRST_ARRIVAL_RELATIVE_TOLERANCE = 1e-5f;

// The first output of an impulse, at the end of the shortest path: it passes only the direct parts of the allpasses,
// so neither the modulation's phase nor the decay changes it, only the level.
float firstArrivalOfAnImpulse(PlateReverb& plate, size_t heldFrames) {
    const size_t shortest = PlateReverb::shortestPathFrames();
    float arrival = 0.0f;
    for (size_t n = 0; n <= heldFrames + shortest; ++n) {
        if (n % BLOCK == 0) plate.set(FULL_LEVEL, PLATE_DECAY_AT_SPACE_MAX_S);
        const float output = plate.process(n == heldFrames ? FULL_SCALE : 0.0f);
        if (n == heldFrames + shortest) arrival = output;
    }
    return arrival;
}

void testANewPlateTakesItsFirstSettingsAtOnce() {
    fx::test::ReverbMemory newMemory;
    fx::test::ReverbMemory heldMemory;
    PlateReverb newPlate(newMemory.pieces());
    PlateReverb heldPlate(heldMemory.pieces());
    const float atOnce = firstArrivalOfAnImpulse(newPlate, 0);
    const size_t heldFrames = blockStartAtOrAfter(fx::test::framesFor(HELD_BEFORE_SECONDS));
    const float held = firstArrivalOfAnImpulse(heldPlate, heldFrames);
    TEST_ASSERT_TRUE_MESSAGE(held != 0.0f, "nothing at the end of the shortest path");
    TEST_ASSERT_FLOAT_WITHIN(FIRST_ARRIVAL_RELATIVE_TOLERANCE * std::fabs(held), held, atOnce);
}

constexpr float FIRST_BLOCK_NOISE_SECONDS = 0.5f;
constexpr float OTHER_DECAY_S = PLATE_DECAY_AT_SPACE_MIN_S;

// Noise through a new plate given `decays` (each at level 1) in its first block, as the chain would if it set the
// plate more than once there, then the last of them every block.
Signal noiseAfterFirstSettings(std::initializer_list<float> decays) {
    fx::test::ReverbMemory memory{std::numeric_limits<float>::quiet_NaN()};
    PlateReverb plate(memory.pieces());
    const Signal noise = fullScaleNoise(FIRST_BLOCK_NOISE_SECONDS);
    Signal output;
    output.reserve(noise.size());
    for (size_t n = 0; n < noise.size(); ++n) {
        if (n == 0) {
            for (float decay : decays) plate.set(FULL_LEVEL, decay);
        } else if (n % BLOCK == 0) {
            plate.set(FULL_LEVEL, *(decays.end() - 1));
        }
        output.push_back(plate.process(noise[n]));
    }
    return output;
}

size_t framesThatDiffer(const Signal& a, const Signal& b) {
    size_t differ = 0;
    for (size_t n = 0; n < a.size(); ++n) {
        if (a[n] != b[n]) ++differ;
    }
    return differ;
}

// The first setting is taken at once, and the same setting again in the first block changes nothing, bit for bit.
void testANewPlateSetTwiceInItsFirstBlockIsTheSameAsOneSetOnce() {
    const Signal once = noiseAfterFirstSettings({PLATE_DECAY_AT_SPACE_MAX_S});
    TEST_ASSERT_TRUE(fx::test::peak(once) > 0.0f);
    TEST_ASSERT_EQUAL_size_t(0, framesThatDiffer(once, noiseAfterFirstSettings({PLATE_DECAY_AT_SPACE_MAX_S,
                                                                                PLATE_DECAY_AT_SPACE_MAX_S})));
}

// And a second, other setting in the first block glides from the first, so the plate sounds unlike one given the
// second alone. A plate whose first setting glided in from 0 would sound the same in both: the targets would be
// replaced before the glide started.
void testASecondSettingInTheFirstBlockGlidesFromTheFirst() {
    const Signal direct = noiseAfterFirstSettings({PLATE_DECAY_AT_SPACE_MAX_S});
    const Signal fromOther = noiseAfterFirstSettings({OTHER_DECAY_S, PLATE_DECAY_AT_SPACE_MAX_S});
    TEST_ASSERT_TRUE_MESSAGE(framesThatDiffer(direct, fromOther) > 0, "the first setting was not taken at once");
}

// ---- T15b: the high-cut ----

constexpr double CORNER_GAIN_DB = -3.0103;
constexpr double CORNER_GAIN_TOLERANCE_DB = 0.5;
constexpr float OCTAVE = 2.0f;
// The highest probe: an octave above a high corner would pass the one-pole's highest corner.
constexpr float HIGHEST_PROBE_HZ = fx::audio::HIGHEST_CORNER_PER_SAMPLE_RATE * static_cast<float>(SAMPLE_RATE_HZ);
// In the middle of the sibilance of a voice ("s", "th": 4 to 9 kHz).
constexpr float SIBILANCE_PROBE_HZ = 8000.0f;
// The plate around the stage is not quite time-invariant (its modulation), so the ratio of two plates' steady outputs
// strays a little from the stage's own gain.
constexpr double STAGE_GAIN_TOLERANCE_DB = 1.0;

// The TPT one-pole's gain, the bilinear transform with the corner prewarped (Zavalishin, The Art of VA Filter Design,
// ch. 3): 1 / sqrt(1 + (tan(pi f / fs) / tan(pi fc / fs))^2). 6 dB per octave above the corner, a little more as f
// nears half the sample rate, where it has its zero: 5.7 dB from a 6 kHz corner to 12 kHz.
double onePoleLowpassGainDb(float hz, float cornerHz) {
    const double ratio = std::tan(fx::test::PI * static_cast<double>(hz) / SAMPLE_RATE_HZ) /
                         std::tan(fx::test::PI * static_cast<double>(cornerHz) / SAMPLE_RATE_HZ);
    return -DB_PER_ENERGY_DECADE * std::log10(1.0 + ratio * ratio);
}

float steadyOutputRms(const Signal& input, float highCutHz) {
    PlateOnMemory plate(PLATE_DECAY_AT_SPACE_MAX_S, FULL_LEVEL, highCutHz);
    const Signal output = throughPlate(plate.plate, input);
    const size_t measured = fx::test::framesFor(SINE_MEASURED_SECONDS);
    return fx::test::rms(fx::test::slice(output, output.size() - measured, measured));
}

// The plate with its configured high-cut against the plate with it off, for a steady sine at `hz`, in dB.
double highCutGainDb(float hz) {
    const Signal input =
        fx::test::sine(fx::test::framesFor(SINE_SETTLE_SECONDS + SINE_MEASURED_SECONDS), hz, SINE_LEVEL);
    return static_cast<double>(dbOf(static_cast<double>(steadyOutputRms(input, PLATE_HIGH_CUT_HZ)) /
                                    static_cast<double>(steadyOutputRms(input, PLATE_HIGH_CUT_OFF_HZ))));
}

void assertTheHighCutsGainAt(float hz, double expectedDb, double toleranceDb) {
    const double gainDb = highCutGainDb(hz);
    if (std::fabs(gainDb - expectedDb) > toleranceDb) {
        fx::test::failWith("%.0f Hz: %.2f dB, expected %.2f dB", static_cast<double>(hz), gainDb, expectedDb);
    }
}

void testTheHighCutIsThreeDecibelsDownAtItsCorner() {
    assertTheHighCutsGainAt(PLATE_HIGH_CUT_HZ, CORNER_GAIN_DB, CORNER_GAIN_TOLERANCE_DB);
}

void testAnOctaveAboveItsCornerTheHighCutFallsAsAOnePole() {
    const float hz = std::min(OCTAVE * PLATE_HIGH_CUT_HZ, HIGHEST_PROBE_HZ);
    assertTheHighCutsGainAt(hz, onePoleLowpassGainDb(hz, PLATE_HIGH_CUT_HZ), STAGE_GAIN_TOLERANCE_DB);
}

void testInTheSibilanceThePlateIsQuieterByTheHighCutsGain() {
    assertTheHighCutsGainAt(SIBILANCE_PROBE_HZ, onePoleLowpassGainDb(SIBILANCE_PROBE_HZ, PLATE_HIGH_CUT_HZ),
                            STAGE_GAIN_TOLERANCE_DB);
}

// Without the toolchain's checksum: the plate with the high-cut on is the plate with it off through the stage alone,
// bit for bit, and any corner at or above the off value is the same pass-through. So off leaves the summed taps
// untouched, and on adds exactly a one-pole at the corner (at level 1 the level multiplies by exactly 1).
constexpr float ABOVE_OFF_HZ = 2.0f * PLATE_HIGH_CUT_OFF_HZ;

Signal noiseThroughPlateWithHighCut(float highCutHz) {
    PlateOnMemory plate(PLATE_DECAY_AT_SPACE_MAX_S, FULL_LEVEL, highCutHz);
    return throughPlate(plate.plate, fullScaleNoise(FIRST_BLOCK_NOISE_SECONDS));
}

void testWithTheHighCutOnThePlateIsThePlateWithItOffThroughTheStageBitForBit() {
    const Signal off = noiseThroughPlateWithHighCut(PLATE_HIGH_CUT_OFF_HZ);
    fx::dsp::OnePoleLowpass stage;
    stage.setCornerHz(PLATE_HIGH_CUT_HZ);
    Signal throughStage;
    throughStage.reserve(off.size());
    for (float sample : off) throughStage.push_back(stage.process(sample));
    TEST_ASSERT_TRUE(fx::test::peak(off) > 0.0f);
    TEST_ASSERT_EQUAL_size_t(0, framesThatDiffer(throughStage, noiseThroughPlateWithHighCut(PLATE_HIGH_CUT_HZ)));
}

void testAnyCornerAtOrAboveTheOffValueIsTheSamePassThrough() {
    const Signal off = noiseThroughPlateWithHighCut(PLATE_HIGH_CUT_OFF_HZ);
    TEST_ASSERT_EQUAL_size_t(0, framesThatDiffer(off, noiseThroughPlateWithHighCut(ABOVE_OFF_HZ)));
    TEST_ASSERT_EQUAL_size_t(0, framesThatDiffer(off, noiseThroughPlateWithHighCut(
                                                         std::numeric_limits<float>::quiet_NaN())));
}

// ---- T15b: with the high-cut off the plate is the T15a plate, bit for bit ----

// A fixed run: a vowel, then a noise burst, then the tail, the settings arriving every block as from the chain and
// never moving (a glide would change the output, the stage alone must not). Fixed numbers, not the configured ones:
// the run is the record.
constexpr float GOLDEN_SECONDS = 4.0f;
constexpr float GOLDEN_VOWEL_SECONDS = 1.5f;
constexpr float GOLDEN_VOWEL_HZ = 220.0f;
constexpr float GOLDEN_VOWEL_LEVEL = 0.6f;
constexpr float GOLDEN_NOISE_FROM_SECONDS = 2.0f;
constexpr float GOLDEN_NOISE_SECONDS = 0.3f;
constexpr float GOLDEN_NOISE_LEVEL = 0.8f;
constexpr uint32_t GOLDEN_NOISE_SEED = 5;
constexpr float GOLDEN_LEVEL = 0.8f;
constexpr float GOLDEN_DECAY_S = 1.9f;
// FNV-1a, 64 bits (Fowler, Noll and Vo): offset basis and prime.
constexpr uint64_t FNV_OFFSET_BASIS = 0xcbf29ce484222325ull;
constexpr uint64_t FNV_PRIME = 0x100000001b3ull;
constexpr unsigned BITS_PER_BYTE = 8;
// The checksum depends on the toolchain: the plate's set-up uses the C library's powf, tanf, sinf and cosf, which can
// differ in the last bit between versions. So each checksum is kept for the toolchain it was recorded on.
struct GoldenChecksum {
    int gccMajor;
    const char* glibcVersion;
    uint64_t checksum;
};
constexpr GoldenChecksum T15A_GOLDEN_CHECKSUMS[] = {
    // Recorded with this test on the unchanged T15a production code (commit b078d34), native env with
    // -ffp-contract=off.
    {15, "2.43", 0xbc41e9049e135c3dull},
};

uint64_t fnv1a(uint64_t hash, uint64_t value, size_t bytes) {
    for (size_t byte = 0; byte < bytes; ++byte) {
        hash ^= (value >> (BITS_PER_BYTE * byte)) & 0xffu;
        hash *= FNV_PRIME;
    }
    return hash;
}

Signal goldenInput() {
    Signal input = fx::test::vowel(fx::test::framesFor(GOLDEN_VOWEL_SECONDS), GOLDEN_VOWEL_HZ, GOLDEN_VOWEL_LEVEL);
    input.resize(fx::test::framesFor(GOLDEN_SECONDS), 0.0f);
    const Signal noise =
        fx::test::whiteNoise(fx::test::framesFor(GOLDEN_NOISE_SECONDS), GOLDEN_NOISE_LEVEL, GOLDEN_NOISE_SEED);
    const auto noiseFrom = static_cast<std::ptrdiff_t>(fx::test::framesFor(GOLDEN_NOISE_FROM_SECONDS));
    std::copy(noise.begin(), noise.end(), input.begin() + noiseFrom);
    return input;
}

uint64_t goldenChecksum(PlateReverb& plate) {
    const Signal input = goldenInput();
    uint64_t hash = FNV_OFFSET_BASIS;
    for (size_t n = 0; n < input.size(); ++n) {
        if (n % fx::audio::BLOCK_FRAMES == 0) plate.set(GOLDEN_LEVEL, GOLDEN_DECAY_S);
        uint32_t bits = 0;
        const float output = plate.process(input[n]);
        std::memcpy(&bits, &output, sizeof bits);
        hash = fnv1a(hash, bits, sizeof bits);
    }
    return fnv1a(hash, input.size(), sizeof(uint64_t));
}

// The C library version, where the build can ask for it.
const char* cLibraryVersion() {
#if defined(__GLIBC__)
    return gnu_get_libc_version();
#else
    return "unknown";
#endif
}

// The checksum recorded for this toolchain, or none when it was never recorded here.
const GoldenChecksum* goldenChecksumForThisToolchain() {
    for (const GoldenChecksum& recorded : T15A_GOLDEN_CHECKSUMS) {
        if (recorded.gccMajor == __GNUC__ && std::strcmp(recorded.glibcVersion, cLibraryVersion()) == 0)
            return &recorded;
    }
    return nullptr;
}

void testWithTheHighCutOffThePlateIsTheT15aPlateBitForBit() {
    fx::test::ReverbMemory memory{std::numeric_limits<float>::quiet_NaN()};
    PlateReverb plate{memory.pieces(), PLATE_HIGH_CUT_OFF_HZ};
    const uint64_t checksum = goldenChecksum(plate);
    const GoldenChecksum* recorded = goldenChecksumForThisToolchain();
    if (recorded == nullptr) {
        char message[160];
        std::snprintf(message, sizeof message, "no checksum recorded for gcc %d, glibc %s; this one gives 0x%016llx",
                      __GNUC__, cLibraryVersion(), static_cast<unsigned long long>(checksum));
        TEST_IGNORE_MESSAGE(message);
    }
    if (checksum != recorded->checksum)
        fx::test::failWith("checksum 0x%016llx, the T15a plate gives 0x%016llx",
                           static_cast<unsigned long long>(checksum),
                           static_cast<unsigned long long>(recorded->checksum));
}

static_assert(!std::is_copy_constructible_v<PlateReverb>, "two plates must never share one buffer");
static_assert(!std::is_copy_assignable_v<PlateReverb>, "two plates must never share one buffer");
}  // namespace

void runPlateReverbTests() {
    // Before the others: an overrun would corrupt the memory they use.
    RUN_TEST(testThePlateWritesOnlyInsideItsMemoryPieces);
    RUN_TEST(testWithAPieceOneFrameShortThePlateIsSilent);
    RUN_TEST(testWithAPieceOneFrameShortThePlateLeavesEveryPieceAlone);
    RUN_TEST(testWithNoMemoryThePlateIsSilent);
    RUN_TEST(testWithAPieceMissingThePlateIsSilent);
    RUN_TEST(testThePlateGivesNothingBeforeTheShortestPath);
    RUN_TEST(testThePlateAnswersAtTheEndOfTheShortestPath);
    RUN_TEST(testTheMeasuredDecayTimeIsNearTheSetting);
    RUN_TEST(testTheDecayTimeAtTheTopOfSpaceIsWithinAQuarterOfTheSetting);
    RUN_TEST(testALongerDecaySettingGivesALongerTail);
    RUN_TEST(testAtTheLongestDecayTheDecayTimeIsFinite);
    RUN_TEST(testTheLongestDecayGivesAStableDecayingTail);
    RUN_TEST(testADecayTimeOfZeroOrBelowGivesAStableDecayingTail);
    RUN_TEST(testANanDecayTimeGivesAStableDecayingTail);
    RUN_TEST(testAnInfiniteDecayTimeGivesAStableDecayingTail);
    RUN_TEST(testAtTheShortestSpaceTheTailIsDenseAfterAHundredMilliseconds);
    RUN_TEST(testAtTheLongestSpaceTheTailIsDenseAfterAHundredMilliseconds);
    RUN_TEST(testASteadyDcInputGivesABoundedOutput);
    RUN_TEST(testAFullScaleNoiseBurstLeavesNoDcInTheTail);
    RUN_TEST(testAtTheShortestSpaceTheTailEndsInExactZeros);
    RUN_TEST(testAtTheLongestSpaceTheTailEndsInExactZeros);
    RUN_TEST(testAtTheLongestDecayTheTailEndsInExactZeros);
    RUN_TEST(testWithDecayAndLevelJumpingEveryBlockTheOutputStaysFinite);
    RUN_TEST(testWithDecayAndLevelJumpingEveryBlockTheOutputStaysUnderThePeakGainBound);
    RUN_TEST(testWithDecayAndLevelJumpingEveryBlockNoiseStaysUnderItsMeasuredPeakGain);
    RUN_TEST(testTheImpulseResponseAtTheLongestDecaySumsInMagnitudeToBelowThePeakGainBound);
    RUN_TEST(testTheImpulseResponseFallsByTheDecayGainPerTankCycle);
    RUN_TEST(testEveryEarlyTankCycleFallsAtLeastAsFastAsTheTailBoundAssumes);
    RUN_TEST(testForSteadyNoiseThePlateIsNearTheInputLevel);
    RUN_TEST(testNoSteadySineGainsMoreThanTheLimit);
    RUN_TEST(testFullScaleNoiseGivesNoNanOrInf);
    RUN_TEST(testTheLevelScalesTheOutput);
    RUN_TEST(testALevelStepComesWithinOnePercentInTheSmoothingTime);
    RUN_TEST(testALevelStepNeverPassesItsTarget);
    RUN_TEST(testALevelStepBarelyMovesInItsFirstBlock);
    RUN_TEST(testALevelGlidingToZeroGivesExactZerosWhileTheVoiceGoesOn);
    RUN_TEST(testALevelGlidingToZeroAsTheVoiceStopsEndsInExactZerosWithinTheTailBound);
    RUN_TEST(testADecayGlidingUpAsTheNoiseStopsEndsInExactZerosWithinTheLongerDecaysBound);
    RUN_TEST(testADecayGlidingDownAsTheNoiseStopsEndsInExactZerosWithinTheLongerDecaysBound);
    RUN_TEST(testTheDecayStepsUpMidTailWithoutAClick);
    RUN_TEST(testTheDecayStepsDownMidTailWithoutAClick);
    RUN_TEST(testAfterADecayGlideTheMeasuredDecayTimeIsNearTheNewSetting);
    RUN_TEST(testANewPlateTakesItsFirstSettingsAtOnce);
    RUN_TEST(testANewPlateSetTwiceInItsFirstBlockIsTheSameAsOneSetOnce);
    RUN_TEST(testASecondSettingInTheFirstBlockGlidesFromTheFirst);
    RUN_TEST(testTheHighCutIsThreeDecibelsDownAtItsCorner);
    RUN_TEST(testAnOctaveAboveItsCornerTheHighCutFallsAsAOnePole);
    RUN_TEST(testInTheSibilanceThePlateIsQuieterByTheHighCutsGain);
    RUN_TEST(testWithTheHighCutOnThePlateIsThePlateWithItOffThroughTheStageBitForBit);
    RUN_TEST(testAnyCornerAtOrAboveTheOffValueIsTheSamePassThrough);
    RUN_TEST(testWithTheHighCutOffThePlateIsTheT15aPlateBitForBit);
}
