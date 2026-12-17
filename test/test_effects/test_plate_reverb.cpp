#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>
#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "dsp/one_pole_lowpass.h"
#include "effects/fx_memory.h"
#include "effects/plate_reverb.h"
#include "failure_messages.h"
#include "fx_config.h"
#include "generators.h"
#include "tail_bounds.h"

using fx::effects::PlateReverb;
using fx::effects::REVERB_MEMORY_FRAMES;
using fx::plate::PLATE_DECAY_AT_SPACE_MAX_S;
using fx::plate::PLATE_DECAY_AT_SPACE_MIN_S;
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
constexpr size_t NO_MEMORY_POINTER_FRAMES = REVERB_MEMORY_FRAMES;
constexpr double SAMPLE_RATE_HZ = fx::test::SAMPLE_RATE_HZ_DOUBLE;
constexpr double MS_PER_SECOND = 1000.0;

float dbOf(double ratio) { return static_cast<float>(DB_PER_AMPLITUDE_DECADE_DOUBLE * std::log10(ratio)); }

size_t framesForMs(float ms) { return fx::test::framesFor(ms / static_cast<float>(MS_PER_SECOND)); }

// A plate on memory full of NaN, as memory handed over may hold anything.
struct PlateOnMemory {
    std::vector<float> memory = std::vector<float>(REVERB_MEMORY_FRAMES, std::numeric_limits<float>::quiet_NaN());
    PlateReverb plate{memory.data(), memory.size()};

    explicit PlateOnMemory(float decaySeconds, float level = FULL_LEVEL) { plate.set(level, decaySeconds); }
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

// Every allpass on the way in has a direct part, and so has the tank's modulated allpass, so an impulse reaches the
// start of both first delays at once: the shortest path through the plate is the shortest tap on a first delay.
constexpr size_t shortestPathFrames() {
    size_t shortest = std::numeric_limits<size_t>::max();
    for (const fx::plate::PlateTap& tap : fx::plate::PLATE_OUTPUT_TAPS) {
        if (tap.line == fx::plate::PlateTapLine::FirstDelay) shortest = std::min(shortest, tap.frames);
    }
    return shortest;
}
constexpr float WET_ONLY_SECONDS = 0.1f;

void testThePlateIsWetOnlyAndStartsAfterTheShortestPath() {
    const Signal response = impulseResponse(PLATE_DECAY_AT_SPACE_MAX_S, WET_ONLY_SECONDS);
    const size_t first = shortestPathFrames();
    for (size_t n = 0; n < first; ++n) {
        if (response[n] != 0.0f) fx::test::failWith("output at frame %zu, before the shortest path %zu", n, first);
    }
    TEST_ASSERT_TRUE_MESSAGE(response[first] != 0.0f, "nothing at the end of the shortest path");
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
// would hold DC at 1 / (1 - decay), up to 28 times PLATE_OUTPUT_GAIN). The step into the DC goes through as a pulse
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
    for (float cell : plate.memory) TEST_ASSERT_TRUE_MESSAGE(cell == 0.0f, "a buffer cell is not exactly 0");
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
// (the l1 norm; e.g. Oppenheim and Schafer, Discrete-Time Signal Processing, BIBO stability). The plate is linear
// for each setting, its l1 norm grows with the decay and is largest at PLATE_LONGEST_DECAY_S (measured 217 there, by
// the test below); moving the decay or the level between blocks only changes gains below 1, and the modulation only
// moves the delays by 24 frames, so the plate's output stays within it (noise peaks far lower: a bound for any input).
constexpr float PLATE_PEAK_GAIN_MAX = 250.0f;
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

void testWithDecayAndLevelJumpingEveryBlockTheOutputStaysFiniteAndBounded() {
    const Signal noise = fullScaleNoise(MOVING_SECONDS);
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

    TEST_ASSERT_FALSE(fx::test::containsNanOrInf(output));
    TEST_ASSERT_FALSE(fx::test::containsSubnormal(output));
    TEST_ASSERT_TRUE(fx::test::peak(output) > 0.0f);
    TEST_ASSERT_TRUE(fx::test::peak(output) <= PLATE_PEAK_GAIN_MAX * fx::test::peak(noise));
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

// One cycle of the tank: both branches' delays and allpasses, left then right.
constexpr size_t cycleFrames() {
    size_t frames = 0;
    for (size_t branch = 0; branch < fx::plate::PLATE_BRANCHES; ++branch) {
        frames += fx::plate::PLATE_MODULATED_ALLPASS_FRAMES[branch] + fx::plate::PLATE_FIRST_DELAY_FRAMES[branch] +
                  fx::plate::PLATE_TANK_ALLPASS_FRAMES[branch] + fx::plate::PLATE_SECOND_DELAY_FRAMES[branch];
    }
    return frames;
}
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
    return static_cast<float>(-3.0 * DB_PER_AMPLITUDE_DECADE_DOUBLE * static_cast<double>(cycleFrames()) /
                              (SAMPLE_RATE_HZ * static_cast<double>(decaySeconds)));
}

double energyOf(const Signal& signal) {
    double sum = 0.0;
    for (float sample : signal) sum += static_cast<double>(sample) * static_cast<double>(sample);
    return sum;
}

void testTheImpulseResponseFallsByTheDecayGainPerTankCycle() {
    const size_t cycle = cycleFrames();
    const size_t frames = (FIRST_MEASURED_CYCLE + MEASURED_CYCLES + 1) * cycle;
    for (float decay : CYCLE_DECAYS_S) {
        fx::dsp::OnePoleLowpass lowpass;
        lowpass.setCornerHz(CYCLE_LOWPASS_HZ);
        Signal response = impulseResponse(decay, static_cast<float>(frames) / static_cast<float>(SAMPLE_RATE_HZ));
        for (float& sample : response) sample = lowpass.process(sample);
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

// ---- 8. Level ----

constexpr float NOISE_RMS = 0.1f;
// Uniform noise of peak a has an RMS of a / sqrt 3.
constexpr float UNIFORM_PEAK_PER_RMS = 1.7320508f;
constexpr float LEVEL_SETTLE_SECONDS = 3.0f;
constexpr float LEVEL_MEASURED_SECONDS = 2.0f;
// The plate's level for steady noise at the top of SPACE (T15b sets the makeup by ear), measured -7.8 dB: below -6 dB,
// so a vowel or melodica note peaking at the CLIP threshold (-3 dBFS) mostly peaks under the output clip's knee
// (median 0.58 over 98..784 Hz, against 0.72 at -6 dB), and above -10 dB, so the reverb still sits near the voice.
constexpr float PLATE_NOISE_GAIN_MIN_DB = -10.0f;
constexpr float PLATE_NOISE_GAIN_MAX_DB = -6.0f;
// Steady sines from 50 Hz to 10 kHz, six to the octave.
constexpr float SINE_LOWEST_HZ = 50.0f;
constexpr float SINE_HIGHEST_HZ = 10000.0f;
constexpr float SINE_STEPS_PER_OCTAVE = 6.0f;
constexpr float SINE_LEVEL = 0.1f;
constexpr float SINE_SETTLE_SECONDS = 2.5f;
constexpr float SINE_MEASURED_SECONDS = 0.5f;
// The most a steady sine gains through the plate at the top of SPACE: measured +0.15 dB at the loudest of 1/24-octave
// steps (462 Hz), with margin. A reverb's gain for single frequencies swings by about 8 dB around its noise gain,
// so holding this at -1.4 dB, where a -3 dBFS sine (0.71) stays under the knee (0.6), would leave noise near -10 dB.
constexpr float PLATE_SINE_GAIN_MAX_DB = 1.5f;

float steadyGainDb(const Signal& input) {
    const Signal output = responseTo(input, PLATE_DECAY_AT_SPACE_MAX_S);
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

void assertSilentForNoise(float* memory, size_t frames) {
    PlateReverb plate(memory, frames);
    plate.set(FULL_LEVEL, PLATE_DECAY_AT_SPACE_MAX_S);
    for (float sample : throughPlate(plate, fullScaleNoise(STABILITY_NOISE_SECONDS))) {
        TEST_ASSERT_TRUE_MESSAGE(sample == 0.0f, "not exactly 0");
    }
}

void testWithTooLittleMemoryThePlateIsSilentAndLeavesTheMemoryAround() {
    std::vector<float> memoryWithGuards(GUARD_FRAMES + REVERB_MEMORY_FRAMES - 1 + GUARD_FRAMES, GUARD_VALUE);
    assertSilentForNoise(memoryWithGuards.data() + GUARD_FRAMES, REVERB_MEMORY_FRAMES - 1);
    for (float cell : memoryWithGuards) TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, cell);
}

void testWithNoMemoryThePlateIsSilent() {
    assertSilentForNoise(nullptr, 0);
    assertSilentForNoise(nullptr, NO_MEMORY_POINTER_FRAMES);
}

void testThePlateWritesOnlyInsideItsMemory() {
    std::vector<float> memoryWithGuards(GUARD_FRAMES + REVERB_MEMORY_FRAMES + GUARD_FRAMES, GUARD_VALUE);
    PlateReverb plate(memoryWithGuards.data() + GUARD_FRAMES, REVERB_MEMORY_FRAMES);
    plate.set(FULL_LEVEL, PLATE_DECAY_AT_SPACE_MAX_S);
    throughPlate(plate, fullScaleNoise(STABILITY_NOISE_SECONDS));

    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.front());
    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.back());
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

static_assert(!std::is_copy_constructible_v<PlateReverb>, "two plates must never share one buffer");
static_assert(!std::is_copy_assignable_v<PlateReverb>, "two plates must never share one buffer");
}  // namespace

void runPlateReverbTests() {
    // Before the others: an overrun would corrupt the memory they use.
    RUN_TEST(testThePlateWritesOnlyInsideItsMemory);
    RUN_TEST(testWithTooLittleMemoryThePlateIsSilentAndLeavesTheMemoryAround);
    RUN_TEST(testWithNoMemoryThePlateIsSilent);
    RUN_TEST(testThePlateIsWetOnlyAndStartsAfterTheShortestPath);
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
    RUN_TEST(testWithDecayAndLevelJumpingEveryBlockTheOutputStaysFiniteAndBounded);
    RUN_TEST(testTheImpulseResponseAtTheLongestDecaySumsInMagnitudeToBelowThePeakGainBound);
    RUN_TEST(testTheImpulseResponseFallsByTheDecayGainPerTankCycle);
    RUN_TEST(testForSteadyNoiseThePlateIsNearTheInputLevel);
    RUN_TEST(testNoSteadySineGainsMoreThanTheLimit);
    RUN_TEST(testFullScaleNoiseGivesNoNanOrInf);
    RUN_TEST(testTheLevelScalesTheOutput);
}
