#include "instruments.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "analyzers.h"
#include "generators.h"

namespace fx::test {
namespace {
using Samples = std::vector<double>;

double secondsAt(size_t frame) { return static_cast<double>(frame) / SAMPLE_RATE_HZ_DOUBLE; }

// How many harmonics of f0 stay below the top frequency even at the highest the fundamental gets.
size_t harmonicCount(double f0Hz, double highestFactor) {
    const double highestF0 = std::max(f0Hz, static_cast<double>(INSTRUMENT_MIN_F0_HZ)) * highestFactor;
    return static_cast<size_t>(std::ceil(static_cast<double>(INSTRUMENT_TOP_HZ) / highestF0)) - 1;
}

double raisedCosine(double position) { return 0.5 - 0.5 * std::cos(PI * std::clamp(position, 0.0, 1.0)); }

// Attack and release as raised cosines that start and end at exact zero. Both are shortened
// in proportion when the note is shorter than their sum.
class Envelope {
 public:
    Envelope(size_t noteFrames, float attackSeconds, float releaseSeconds) {
        double attack = static_cast<double>(framesFor(attackSeconds));
        double release = static_cast<double>(framesFor(releaseSeconds));
        const double total = static_cast<double>(noteFrames);
        if (attack + release > total) {
            const double shrink = total / (attack + release);
            attack *= shrink;
            release *= shrink;
        }
        attackFrames_ = attack;
        releaseFrames_ = release;
        lastFrame_ = noteFrames - 1;
    }

    double gainAt(size_t frame) const {
        const double fromEnd = static_cast<double>(lastFrame_ - frame);
        const double rising = attackFrames_ > 0.0 ? raisedCosine(static_cast<double>(frame) / attackFrames_) : 1.0;
        const double falling = releaseFrames_ > 0.0 ? raisedCosine(fromEnd / releaseFrames_) : 1.0;
        return rising * falling;
    }

 private:
    double attackFrames_ = 0.0;
    double releaseFrames_ = 0.0;
    size_t lastFrame_ = 0;
};

void applyEnvelope(Samples& samples, const Envelope& envelope) {
    for (size_t n = 0; n < samples.size(); ++n) samples[n] *= envelope.gainAt(n);
}

Signal scaledToPeak(const Samples& samples, float level) {
    double largest = 0.0;
    for (double sample : samples) largest = std::max(largest, std::abs(sample));
    const double gain = largest > 0.0 ? static_cast<double>(level) / largest : 0.0;
    Signal signal(samples.size());
    for (size_t n = 0; n < samples.size(); ++n) signal[n] = static_cast<float>(samples[n] * gain);
    return signal;
}

double formantEnvelopeAt(double frequencyHz) {
    double amplitude = VOWEL_FLOOR_GAIN;
    for (const Formant& formant : VOWEL_FORMANTS) {
        const double halfBandwidth = static_cast<double>(formant.bandwidthHz) / 2.0;
        const double offset = (frequencyHz - static_cast<double>(formant.centreHz)) / halfBandwidth;
        amplitude += static_cast<double>(formant.gain) / (1.0 + offset * offset);
    }
    return amplitude;
}

double melodicaHarmonicAmplitude(size_t harmonic) {
    const double n = static_cast<double>(harmonic);
    return (harmonic % 2 == 1 ? 1.0 : static_cast<double>(MELODICA_EVEN_HARMONIC_GAIN)) / n;
}

// The phase of the fundamental with vibrato: the integral of f0 * (1 + depth * sin(2 pi rate t)).
double vibratoPhase(double f0Hz, double depth, double t) {
    const double rate = static_cast<double>(VOWEL_VIBRATO_HZ);
    const double wobble = depth * (1.0 - std::cos(2.0 * PI * rate * t)) / (2.0 * PI * rate);
    return 2.0 * PI * f0Hz * (t + wobble);
}
}  // namespace

Signal vowel(size_t frames, float f0Hz, float level, float vibratoDepth) {
    if (frames == 0) return {};
    const double f0 = f0Hz;
    const double depth = vibratoDepth;
    const size_t harmonics = harmonicCount(f0, 1.0 + std::abs(depth));
    Samples samples(frames, 0.0);
    Samples phases(frames);
    for (size_t i = 0; i < frames; ++i) phases[i] = vibratoPhase(f0, depth, secondsAt(i));
    for (size_t n = 1; n <= harmonics; ++n) {
        const double order = static_cast<double>(n);
        const double amplitude = formantEnvelopeAt(order * f0);
        for (size_t i = 0; i < frames; ++i) samples[i] += amplitude * std::sin(order * phases[i]);
    }
    applyEnvelope(samples, Envelope(frames, VOWEL_ATTACK_SECONDS, VOWEL_RELEASE_SECONDS));
    return scaledToPeak(samples, level);
}

Signal melodica(size_t frames, float f0Hz, float level) {
    if (frames == 0) return {};
    const double f0 = f0Hz;
    Samples samples(frames, 0.0);
    for (size_t n = 1; n <= harmonicCount(f0, 1.0); ++n) {
        const double order = static_cast<double>(n);
        const double amplitude = melodicaHarmonicAmplitude(n);
        for (size_t i = 0; i < frames; ++i) {
            samples[i] += amplitude * std::sin(2.0 * PI * order * f0 * secondsAt(i));
        }
    }
    const float harmonicsPeak = peak(Signal(samples.begin(), samples.end()));
    const Signal breath = whiteNoise(frames, MELODICA_BREATH_RATIO * harmonicsPeak, MELODICA_BREATH_SEED);
    for (size_t i = 0; i < frames; ++i) samples[i] += static_cast<double>(breath[i]);
    applyEnvelope(samples, Envelope(frames, MELODICA_ATTACK_SECONDS, MELODICA_RELEASE_SECONDS));
    return scaledToPeak(samples, level);
}

Signal pluck(size_t frames, float f0Hz, float level) {
    if (frames == 0) return {};
    const double f0 = f0Hz;
    Samples samples(frames, 0.0);
    for (size_t n = 1; n <= harmonicCount(f0, 1.0); ++n) {
        const double order = static_cast<double>(n);
        const double decaySeconds = static_cast<double>(PLUCK_DECAY_SECONDS) / order;
        for (size_t i = 0; i < frames; ++i) {
            const double t = secondsAt(i);
            samples[i] += (1.0 / order) * std::exp(-t / decaySeconds) * std::sin(2.0 * PI * order * f0 * t);
        }
    }
    applyEnvelope(samples, Envelope(frames, PLUCK_ATTACK_SECONDS, PLUCK_RELEASE_SECONDS));
    return scaledToPeak(samples, level);
}
}  // namespace fx::test
