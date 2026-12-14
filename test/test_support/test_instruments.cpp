#include <unity.h>

#include <cmath>
#include <functional>
#include <string>

#include "analyzers.h"
#include "audio_signal.h"
#include "fx_config.h"
#include "instruments.h"

using fx::test::amplitudeAt;
using fx::test::framesFor;
using fx::test::Signal;

namespace {
using Instrument = std::function<Signal(size_t, float, float)>;

constexpr float NOTE_HZ = 220.0f;
constexpr float LEVEL = 0.5f;
// The note is scaled in double and rounded once to float.
constexpr float PEAK_TOLERANCE = 1e-5f;
// The release ends exactly at zero; this is the allowed distance of the last sample from it.
constexpr float LAST_SAMPLE_TOLERANCE = 1e-3f;
// Leakage of a Hann window 1 kHz away from the nearest harmonic is far below this.
constexpr float ABSENT_HARMONIC_LIMIT = 1e-4f;
// Harmonic 5 decays 5 times faster than the fundamental, so by 1 s its share has fallen to
// about e^-8 of the early value; half leaves a wide margin and still fails when all decay alike.
constexpr float PLUCK_BRIGHTNESS_FALL = 0.5f;
constexpr float ABOVE_TOP_HZ = 9000.0f;
// Long enough for the window to resolve the 220 Hz spacing of harmonics, short enough for the
// highest pluck harmonics (time constant 12 ms at harmonic 41) to be still sounding.
constexpr float PLUCK_ABSENT_WINDOW_SECONDS = 0.02f;
// The first quarter of a raised-cosine attack has a gain of at most 0.15, so its level stays
// well below a quarter of the level just after the attack.
constexpr float ATTACK_START_LIMIT = 0.25f;
// The integrated vibrato phase gives the third harmonic J0(1.2) = 0.67 of its steady amplitude.
constexpr float VIBRATO_SPREAD_FLOOR = 0.55f;
// Measured for a vibrato of 1 % at 5.5 Hz on the third harmonic: it keeps about two thirds.
constexpr float VIBRATO_SPREAD_LIMIT = 0.85f;
// The pluck's last 100 ms is about 0.07 of its first 100 ms; one tenth leaves room.
constexpr float PLUCK_DECAY_LIMIT = 0.1f;

size_t oneSecond() { return fx::test::framesFor(1.0f); }

float nearestHarmonicHz(float f0Hz, float targetHz) { return f0Hz * std::round(targetHz / f0Hz); }

void forEachInstrument(const std::function<void(const char*, const Instrument&)>& check) {
    check("vowel", [](size_t n, float f0, float level) { return fx::test::vowel(n, f0, level); });
    check("melodica", [](size_t n, float f0, float level) { return fx::test::melodica(n, f0, level); });
    check("pluck", [](size_t n, float f0, float level) { return fx::test::pluck(n, f0, level); });
}

float attackSecondsOf(const std::string& name) {
    if (name == "vowel") return fx::test::VOWEL_ATTACK_SECONDS;
    if (name == "melodica") return fx::test::MELODICA_ATTACK_SECONDS;
    return fx::test::PLUCK_ATTACK_SECONDS;
}

void testInstrumentsHaveRequestedLengthPeakAndExactEnds() {
    forEachInstrument([](const char* name, const Instrument& make) {
        const Signal note = make(oneSecond(), NOTE_HZ, LEVEL);
        TEST_ASSERT_EQUAL_size_t_MESSAGE(oneSecond(), note.size(), name);
        TEST_ASSERT_FLOAT_WITHIN_MESSAGE(PEAK_TOLERANCE, LEVEL, fx::test::peak(note), name);
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f, note.front(), name);
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f, note.back(), name);
        TEST_ASSERT_FALSE_MESSAGE(fx::test::containsNanOrInf(note), name);
    });
}

void testInstrumentsFadeInOverTheirAttack() {
    forEachInstrument([](const char* name, const Instrument& make) {
        const Signal note = make(oneSecond(), NOTE_HZ, LEVEL);
        const size_t attackFrames = framesFor(attackSecondsOf(name));
        const size_t quarter = attackFrames / 4;
        const float start = fx::test::rms(fx::test::slice(note, 0, quarter));
        const float after = fx::test::rms(fx::test::slice(note, attackFrames, quarter));
        TEST_ASSERT_LESS_THAN_FLOAT_MESSAGE(ATTACK_START_LIMIT * after, start, name);
    });
}

void testInstrumentsGiveIdenticalSamplesForIdenticalArguments() {
    forEachInstrument([](const char* name, const Instrument& make) {
        const Signal first = make(oneSecond(), NOTE_HZ, LEVEL);
        const Signal second = make(oneSecond(), NOTE_HZ, LEVEL);
        TEST_ASSERT_TRUE_MESSAGE(first == second, name);
    });
}

float amplitudeAtAbsentHarmonic(const Signal& note) {
    return amplitudeAt(note, nearestHarmonicHz(NOTE_HZ, ABOVE_TOP_HZ));
}

void testVowelHasNoHarmonicAboveTheTopFrequency() {
    TEST_ASSERT_LESS_THAN_FLOAT(ABSENT_HARMONIC_LIMIT, amplitudeAtAbsentHarmonic(fx::test::vowel(oneSecond(), NOTE_HZ, LEVEL)));
}

void testMelodicaHasNoHarmonicAboveTheTopFrequency() {
    const Signal note = fx::test::melodica(oneSecond(), NOTE_HZ, LEVEL);
    TEST_ASSERT_LESS_THAN_FLOAT(ABSENT_HARMONIC_LIMIT, amplitudeAtAbsentHarmonic(note));
}

void testPluckHasNoHarmonicAboveTheTopFrequency() {
    // Harmonic 41 dies away within about 12 ms, so a 1 s window would hide it: look at the start.
    const Signal note = fx::test::pluck(oneSecond(), NOTE_HZ, LEVEL);
    const Signal start = fx::test::slice(note, 0, framesFor(PLUCK_ABSENT_WINDOW_SECONDS));
    TEST_ASSERT_LESS_THAN_FLOAT(ABSENT_HARMONIC_LIMIT, amplitudeAtAbsentHarmonic(start));
}

void testVowelHasAFormantNear730Hz() {
    const float f0 = 110.0f;
    const Signal note = fx::test::vowel(oneSecond(), f0, LEVEL);
    const float atFormant = amplitudeAt(note, nearestHarmonicHz(f0, 730.0f));
    TEST_ASSERT_GREATER_THAN_FLOAT(2.0f * amplitudeAt(note, nearestHarmonicHz(f0, 4000.0f)), atFormant);
    TEST_ASSERT_GREATER_THAN_FLOAT(amplitudeAt(note, f0), atFormant);
}

void testVowelVibratoSpreadsTheHarmonicEnergy() {
    const float thirdHarmonicHz = 3.0f * NOTE_HZ;
    const float steady = amplitudeAt(fx::test::vowel(oneSecond(), NOTE_HZ, LEVEL, 0.0f), thirdHarmonicHz);
    const float withVibrato = amplitudeAt(fx::test::vowel(oneSecond(), NOTE_HZ, LEVEL), thirdHarmonicHz);
    TEST_ASSERT_LESS_THAN_FLOAT(VIBRATO_SPREAD_LIMIT * steady, withVibrato);
    TEST_ASSERT_GREATER_THAN_FLOAT(VIBRATO_SPREAD_FLOOR * steady, withVibrato);
}

void testMelodicaSecondHarmonicIsWeakerThanThird() {
    const Signal note = fx::test::melodica(oneSecond(), NOTE_HZ, LEVEL);
    TEST_ASSERT_LESS_THAN_FLOAT(amplitudeAt(note, 3.0f * NOTE_HZ), amplitudeAt(note, 2.0f * NOTE_HZ));
}

Signal pluckWindow(const Signal& note, size_t start) { return fx::test::slice(note, start, framesFor(0.1f)); }

size_t pluckAttackFrames() { return framesFor(fx::test::PLUCK_ATTACK_SECONDS); }

void testPluckDiesAway() {
    const Signal note = fx::test::pluck(framesFor(1.5f), NOTE_HZ, LEVEL);
    const size_t beforeRelease = note.size() - framesFor(fx::test::PLUCK_RELEASE_SECONDS) - framesFor(0.1f);
    const float early = fx::test::rms(pluckWindow(note, pluckAttackFrames()));
    const float late = fx::test::rms(pluckWindow(note, beforeRelease));
    TEST_ASSERT_LESS_THAN_FLOAT(PLUCK_DECAY_LIMIT * early, late);
}

void testPluckHigherHarmonicsDieAwayFasterThanTheFundamental() {
    const Signal note = fx::test::pluck(framesFor(1.5f), NOTE_HZ, LEVEL);
    const size_t late = framesFor(1.0f);
    const auto brightness = [&](size_t start) {
        const Signal window = pluckWindow(note, start);
        return amplitudeAt(window, 5.0f * NOTE_HZ) / amplitudeAt(window, NOTE_HZ);
    };
    TEST_ASSERT_LESS_THAN_FLOAT(PLUCK_BRIGHTNESS_FALL * brightness(pluckAttackFrames()), brightness(late));
}
}  // namespace

void runInstrumentTests() {
    RUN_TEST(testInstrumentsHaveRequestedLengthPeakAndExactEnds);
    RUN_TEST(testInstrumentsGiveIdenticalSamplesForIdenticalArguments);
    RUN_TEST(testInstrumentsFadeInOverTheirAttack);
    RUN_TEST(testVowelHasNoHarmonicAboveTheTopFrequency);
    RUN_TEST(testMelodicaHasNoHarmonicAboveTheTopFrequency);
    RUN_TEST(testPluckHasNoHarmonicAboveTheTopFrequency);
    RUN_TEST(testVowelHasAFormantNear730Hz);
    RUN_TEST(testVowelVibratoSpreadsTheHarmonicEnergy);
    RUN_TEST(testMelodicaSecondHarmonicIsWeakerThanThird);
    RUN_TEST(testPluckDiesAway);
    RUN_TEST(testPluckHigherHarmonicsDieAwayFasterThanTheFundamental);
}
