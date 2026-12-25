// A build-up at the top of FEEDBACK stays clean: what the box adds to a sung or played sound itself.
// Two notes a major third apart (a voice's partials beat like this too) swell in syllables into the box. A clean
// box returns only the harmonics of the two notes, whatever their waveform; a gain that moves within the wave, and
// every bend of the waveform, puts sound between them. That sound, over the whole output, is the distortion here.
#include <unity.h>

#include <cmath>
#include <complex>
#include <cstddef>
#include <utility>
#include <vector>

#include "analyzers.h"
#include "failure_messages.h"
#include "panel/panel_state.h"
#include "render_target.h"
#include "targets.h"

using fx::panel::DelayMode;
using fx::test::Signal;

namespace {
enum class Waveform { Sine, Saw, Square };

// Low, middle and high notes: the ones with the most distortion of eight measured between 82 and 988 Hz.
constexpr double NOTES_HZ[] = {110.0, 165.0, 330.0, 660.0};
// Not a whole-number ratio, so the products of the two notes fall between their harmonics.
constexpr double UPPER_NOTE_RATIO = 1.26;
constexpr double HIGHEST_HARMONIC_HZ = 8000.0;
constexpr double QUIET_LEVEL = 0.45;
constexpr double LOUD_LEVEL = 0.9;
constexpr double SYLLABLE_SECONDS = 0.4;
constexpr float BUILD_UP_TIME = 0.4f;
// The last stretch of the run is measured, once the loop has filled up. A power of two for the transform.
constexpr size_t MEASURED_FRAMES = 131072;
constexpr size_t FILLING_FRAMES = fx::audio::SAMPLE_RATE_HZ;
// Around each harmonic: the syllables' own side bands and the window.
constexpr double HARMONIC_HALF_WIDTH_HZ = 12.0;
// Until 2026-12-25 (limiters with a 5 ms attack, the loop's saturation at 0.9) the worst was 4.7 % for sines, 10.8 %
// for saws and 7.9 % for squares.
constexpr double LARGEST_SINE_DISTORTION = 0.01;
constexpr double LARGEST_RICH_DISTORTION = 0.015;

// A short note left to go round in the loop, near the middle of the loop's band, where it lasts.
constexpr double RINGING_NOTE_HZ = 670.0;
constexpr double RINGING_NOTE_SECONDS = 0.1;
constexpr double RINGING_NOTE_LEVEL = 0.8;
constexpr size_t RINGING_FRAMES = 40 * fx::audio::SAMPLE_RATE_HZ;
constexpr float RINGING_TIMES[] = {0.0f, 0.2f, 0.4f, 0.7f, 1.0f};
// The note is a sine, so whatever sounds above this many times its frequency was added.
constexpr double ABOVE_THE_NOTE_RATIO = 1.5;
// With a slow attack but no hold: 6 % and a peak of 0.90. With the 5 ms attack of before: 5.1 %.
constexpr double LARGEST_RINGING_DISTORTION = 0.02;
constexpr float LOUDEST_RINGING_PEAK = 0.55f;

double harmonicLevel(Waveform waveform, int harmonic) {
    const bool isOdd = harmonic % 2 == 1;
    switch (waveform) {
        case Waveform::Sine: return harmonic == 1 ? 1.0 : 0.0;
        case Waveform::Saw: return 0.55 / harmonic;
        case Waveform::Square: return isOdd ? 0.825 / harmonic : 0.0;
    }
    return 0.0;
}

// Band-limited, so nothing in the input folds back between the harmonics.
void addNote(std::vector<double>& sound, Waveform waveform, double hz, double level) {
    for (int harmonic = 1; harmonic * hz < HIGHEST_HARMONIC_HZ; ++harmonic) {
        const double amplitude = level * harmonicLevel(waveform, harmonic);
        if (amplitude == 0.0) continue;
        const double step = 2.0 * fx::test::PI * harmonic * hz / fx::test::SAMPLE_RATE_HZ_DOUBLE;
        for (size_t n = 0; n < sound.size(); ++n) sound[n] += amplitude * std::sin(step * static_cast<double>(n));
    }
}

Signal syllablesOfTwoNotes(Waveform waveform, double hz, double level) {
    std::vector<double> sound(FILLING_FRAMES + MEASURED_FRAMES, 0.0);
    addNote(sound, waveform, hz, level / 2.0);
    addNote(sound, waveform, hz * UPPER_NOTE_RATIO, level / 2.0);
    Signal signal(sound.size());
    for (size_t n = 0; n < sound.size(); ++n) {
        const double seconds = static_cast<double>(n) / fx::test::SAMPLE_RATE_HZ_DOUBLE;
        const double swell = std::sin(fx::test::PI * seconds / SYLLABLE_SECONDS);
        signal[n] = static_cast<float>(sound[n] * swell * swell);
    }
    return signal;
}

// The iterative radix-2 transform (Cooley and Tukey); the size a power of two.
void transform(std::vector<std::complex<double>>& values) {
    const size_t size = values.size();
    for (size_t i = 1, j = 0; i < size; ++i) {
        size_t bit = size >> 1;
        for (; (j & bit) != 0; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(values[i], values[j]);
    }
    for (size_t span = 2; span <= size; span <<= 1) {
        const std::complex<double> turn = std::polar(1.0, -2.0 * fx::test::PI / static_cast<double>(span));
        for (size_t start = 0; start < size; start += span) {
            std::complex<double> phase = 1.0;
            for (size_t k = 0; k < span / 2; ++k) {
                const std::complex<double> even = values[start + k];
                const std::complex<double> odd = values[start + k + span / 2] * phase;
                values[start + k] = even + odd;
                values[start + k + span / 2] = even - odd;
                phase *= turn;
            }
        }
    }
}

bool isAHarmonicOf(double noteHz, double hz) {
    const double harmonic = std::round(hz / noteHz);
    return harmonic >= 1.0 && std::fabs(hz - harmonic * noteHz) <= HARMONIC_HALF_WIDTH_HZ;
}

// The RMS of the frequencies `isAdded` picks, over the RMS of everything (Blackman window).
template <typename IsAdded>
double shareOfTheAdded(const Signal& output, IsAdded isAdded) {
    std::vector<std::complex<double>> spectrum(MEASURED_FRAMES);
    const size_t from = output.size() - MEASURED_FRAMES;
    for (size_t n = 0; n < MEASURED_FRAMES; ++n) {
        const double turn = 2.0 * fx::test::PI * static_cast<double>(n) / static_cast<double>(MEASURED_FRAMES);
        const double window = 0.42 - 0.5 * std::cos(turn) + 0.08 * std::cos(2.0 * turn);
        spectrum[n] = static_cast<double>(output[from + n]) * window;
    }
    transform(spectrum);
    double all = 0.0;
    double added = 0.0;
    for (size_t bin = 0; bin < MEASURED_FRAMES / 2; ++bin) {
        const double binHz =
            static_cast<double>(bin) * fx::test::SAMPLE_RATE_HZ_DOUBLE / static_cast<double>(MEASURED_FRAMES);
        const double power = std::norm(spectrum[bin]);
        all += power;
        if (isAdded(binHz)) added += power;
    }
    return std::sqrt(added / all);
}

double shareBetweenTheHarmonics(const Signal& output, double hz) {
    return shareOfTheAdded(output, [hz](double binHz) {
        return !isAHarmonicOf(hz, binHz) && !isAHarmonicOf(hz * UPPER_NOTE_RATIO, binHz);
    });
}

// FEEDBACK at the top in CHAOS, everything else open. The tape without wow, flutter and drift, which would smear the
// harmonics into the gaps; its limiters and saturation are the box's.
Signal throughTheOpenBox(const Signal& input, float time) {
    fx::effects::TapeCharacter character = fx::effects::TapeCharacter::configured();
    character.wowDepth = 0.0f;
    character.flutterDepth = 0.0f;
    character.driftDepth = 0.0f;
    fx::test::BoxTarget box(character);
    fx::panel::PanelState panel{};
    panel.send = 1.0f;
    panel.time = time;
    panel.feedback = 1.0f;
    panel.level = 1.0f;
    panel.tone = 0.0f;
    panel.space = 0.0f;
    panel.pedal = 1.0f;
    panel.mode = DelayMode::Chaos;
    return fx::test::processInBlocks(box, input, panel);
}

double distortionOf(Waveform waveform, double hz, double level) {
    return shareBetweenTheHarmonics(throughTheOpenBox(syllablesOfTwoNotes(waveform, hz, level), BUILD_UP_TIME), hz);
}

Signal shortNote() {
    Signal signal(RINGING_FRAMES, 0.0f);
    const double frames = RINGING_NOTE_SECONDS * fx::test::SAMPLE_RATE_HZ_DOUBLE;
    for (size_t n = 0; static_cast<double>(n) < frames; ++n) {
        const double swell = std::sin(fx::test::PI * static_cast<double>(n) / frames);
        const double turn = 2.0 * fx::test::PI * RINGING_NOTE_HZ * static_cast<double>(n);
        signal[n] = static_cast<float>(RINGING_NOTE_LEVEL * swell * swell *
                                       std::sin(turn / fx::test::SAMPLE_RATE_HZ_DOUBLE));
    }
    return signal;
}

void assertABuildUpStaysClean(Waveform waveform, double largest) {
    for (double level : {QUIET_LEVEL, LOUD_LEVEL}) {
        for (double hz : NOTES_HZ) {
            const double distortion = distortionOf(waveform, hz, level);
            if (!(distortion <= largest))
                fx::test::failWith("%.0f Hz at %.2f: %.2f %% distortion, at most %.2f %%", hz, level,
                                   100.0 * distortion, 100.0 * largest);
        }
    }
}

void testABuildUpOfSinesStaysClean() { assertABuildUpStaysClean(Waveform::Sine, LARGEST_SINE_DISTORTION); }
void testABuildUpOfSawsStaysClean() { assertABuildUpStaysClean(Waveform::Saw, LARGEST_RICH_DISTORTION); }
void testABuildUpOfSquaresStaysClean() { assertABuildUpStaysClean(Waveform::Square, LARGEST_RICH_DISTORTION); }

void testAShortNoteLeftInChaosStaysCleanAndDoesNotGrow() {
    for (float time : RINGING_TIMES) {
        const Signal output = throughTheOpenBox(shortNote(), time);
        const double distortion =
            shareOfTheAdded(output, [](double binHz) { return binHz > ABOVE_THE_NOTE_RATIO * RINGING_NOTE_HZ; });
        const float peak = fx::test::peak(fx::test::slice(output, output.size() - MEASURED_FRAMES, MEASURED_FRAMES));
        if (!(distortion <= LARGEST_RINGING_DISTORTION && peak <= LOUDEST_RINGING_PEAK))
            fx::test::failWith("TIME %.1f: %.2f %% distortion, a peak of %.2f", static_cast<double>(time),
                               100.0 * distortion, static_cast<double>(peak));
    }
}
}  // namespace

void runCleanBuildUpTests() {
    RUN_TEST(testABuildUpOfSinesStaysClean);
    RUN_TEST(testABuildUpOfSawsStaysClean);
    RUN_TEST(testABuildUpOfSquaresStaysClean);
    RUN_TEST(testAShortNoteLeftInChaosStaysCleanAndDoesNotGrow);
}
