#include "analyzers.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <vector>

namespace fx::test {
namespace {
// How often amplitudeAt sets its turning phasors exactly.
constexpr size_t RESYNC_FRAMES = 4096;

double sumOfSquares(const Signal& signal, size_t start, size_t end) {
    double sum = 0.0;
    for (size_t n = start; n < end; ++n) sum += static_cast<double>(signal[n]) * static_cast<double>(signal[n]);
    return sum;
}

double rmsOf(const Signal& signal, size_t start, size_t end) {
    return end > start ? std::sqrt(sumOfSquares(signal, start, end) / static_cast<double>(end - start)) : 0.0;
}

double decibelsToRatio(double decibels) { return std::pow(10.0, decibels / 20.0); }

size_t loudestFrame(const Signal& signal) {
    const auto louder = [](float a, float b) { return std::fabs(a) < std::fabs(b); };
    return static_cast<size_t>(std::max_element(signal.begin(), signal.end(), louder) - signal.begin());
}

// The decay is measurable when the last window has faded far enough below the loudest one.
bool fadesFarEnough(const Signal& signal) {
    const size_t window = framesFor(DECAY_WINDOW_SECONDS);
    if (window == 0 || signal.size() < 2 * window) return false;
    double loudestRms = 0.0;
    for (size_t start = 0; start + window <= signal.size(); start += window) {
        loudestRms = std::max(loudestRms, rmsOf(signal, start, start + window));
    }
    const double lastRms = rmsOf(signal, signal.size() - window, signal.size());
    const double requiredFade = decibelsToRatio(-static_cast<double>(DECAY_REQUIRED_FADE_DB));
    return loudestRms > 0.0 && lastRms <= loudestRms * requiredFade;
}

// Schroeder backward integration (J. Acoust. Soc. Am. 37, 1965): the energy left from each
// frame on, in dB relative to the energy left at `start`.
std::vector<double> energyDecayCurveDb(const Signal& signal, size_t start) {
    std::vector<double> energy(signal.size() - start);
    double remaining = 0.0;
    for (size_t n = signal.size(); n-- > start;) {
        remaining += static_cast<double>(signal[n]) * static_cast<double>(signal[n]);
        energy[n - start] = remaining;
    }
    const double total = energy.front();
    std::vector<double> decibels(energy.size());
    for (size_t i = 0; i < energy.size(); ++i) {
        decibels[i] = energy[i] > 0.0 ? 10.0 * std::log10(energy[i] / total) : -std::numeric_limits<double>::infinity();
    }
    return decibels;
}

// Least-squares slope of the curve, in dB per second, over the points between the two limits.
std::optional<double> fittedSlopeDbPerSecond(const std::vector<double>& curveDb, double upperDb, double lowerDb) {
    double count = 0.0, sumT = 0.0, sumDb = 0.0, sumTT = 0.0, sumTDb = 0.0;
    for (size_t i = 0; i < curveDb.size(); ++i) {
        if (curveDb[i] > upperDb || curveDb[i] < lowerDb) continue;
        const double t = static_cast<double>(i) / SAMPLE_RATE_HZ_DOUBLE;
        count += 1.0;
        sumT += t;
        sumDb += curveDb[i];
        sumTT += t * t;
        sumTDb += t * curveDb[i];
    }
    const double spread = count * sumTT - sumT * sumT;
    if (count < 2.0 || spread <= 0.0) return std::nullopt;
    return (count * sumTDb - sumT * sumDb) / spread;
}

double interpolatedRisingCrossing(const Signal& signal, size_t n) {
    const double before = static_cast<double>(signal[n - 1]);
    const double after = static_cast<double>(signal[n]);
    return static_cast<double>(n - 1) + before / (before - after);
}
}  // namespace

float peak(const Signal& signal) { return signal.empty() ? 0.0f : std::fabs(signal[loudestFrame(signal)]); }

float rms(const Signal& signal) { return static_cast<float>(rmsOf(signal, 0, signal.size())); }

float dcOffset(const Signal& signal) {
    if (signal.empty()) return 0.0f;
    double sum = 0.0;
    for (float sample : signal) sum += static_cast<double>(sample);
    return static_cast<float>(sum / static_cast<double>(signal.size()));
}

bool containsNanOrInf(const Signal& signal) {
    return std::any_of(signal.begin(), signal.end(), [](float sample) { return !std::isfinite(sample); });
}

bool containsSubnormal(const Signal& signal) {
    return std::any_of(signal.begin(), signal.end(),
                       [](float sample) { return std::fpclassify(sample) == FP_SUBNORMAL; });
}

float amplitudeAt(const Signal& signal, float frequencyHz) {
    return amplitudeAt(signal, frequencyHz, SAMPLE_RATE_HZ_DOUBLE);
}

float amplitudeAt(const Signal& signal, float frequencyHz, double sampleRateHz) {
    // Single-bin DTFT with a symmetric Hann window, normalised by the window's coherent gain. The DFT's and the
    // window's phasors turn by multiplication and are set exactly every RESYNC_FRAMES frames, so their rounding stays
    // near 1e-13 and the cost is a few multiplications a frame (a spectrum scan calls this thousands of times).
    const size_t frames = signal.size();
    if (frames < 3) return 0.0f;
    const double omega = 2.0 * PI * static_cast<double>(frequencyHz) / sampleRateHz;
    const double windowStep = 2.0 * PI / static_cast<double>(frames - 1);
    const std::complex<double> turn = std::polar(1.0, -omega);
    const std::complex<double> windowTurn = std::polar(1.0, windowStep);
    std::complex<double> phasor = 1.0;
    std::complex<double> windowPhasor = 1.0;
    std::complex<double> sum = 0.0;
    double windowSum = 0.0;
    for (size_t n = 0; n < frames; ++n) {
        if (n % RESYNC_FRAMES == 0) {
            const double index = static_cast<double>(n);
            phasor = std::polar(1.0, -omega * index);
            windowPhasor = std::polar(1.0, windowStep * index);
        }
        const double window = 0.5 - 0.5 * windowPhasor.real();
        sum += window * static_cast<double>(signal[n]) * phasor;
        windowSum += window;
        phasor *= turn;
        windowPhasor *= windowTurn;
    }
    return static_cast<float>(2.0 * std::abs(sum) / windowSum);
}

Signal lowpassed(const Signal& signal, float cornerHz) {
    const double share = 1.0 - std::exp(-2.0 * PI * static_cast<double>(cornerHz) / SAMPLE_RATE_HZ_DOUBLE);
    Signal output;
    output.reserve(signal.size());
    double state = 0.0;
    for (float sample : signal) {
        state += share * (static_cast<double>(sample) - state);
        output.push_back(static_cast<float>(state));
    }
    return output;
}

float gainDbAt(const Signal& input, const Signal& output, float frequencyHz) {
    const double in = static_cast<double>(amplitudeAt(input, frequencyHz));
    const double out = static_cast<double>(amplitudeAt(output, frequencyHz));
    return static_cast<float>(20.0 * std::log10(out / in));
}

std::optional<size_t> firstArrival(const Signal& signal, float threshold) {
    const auto above = [threshold](float sample) { return std::fabs(sample) > threshold; };
    const auto found = std::find_if(signal.begin(), signal.end(), above);
    if (found == signal.end()) return std::nullopt;
    return static_cast<size_t>(found - signal.begin());
}

std::optional<float> decayTimeSeconds(const Signal& signal) {
    if (!fadesFarEnough(signal)) return std::nullopt;
    const std::vector<double> curveDb = energyDecayCurveDb(signal, loudestFrame(signal));
    const auto slope = fittedSlopeDbPerSecond(curveDb, static_cast<double>(DECAY_FIT_START_DB),
                                              static_cast<double>(DECAY_FIT_END_DB));
    if (!slope || *slope >= 0.0) return std::nullopt;
    return static_cast<float>(-static_cast<double>(DECAY_TIME_FALL_DB) / *slope);
}

std::optional<float> pitchHz(const Signal& signal) {
    size_t crossings = 0;
    double first = 0.0, last = 0.0;
    for (size_t n = 1; n < signal.size(); ++n) {
        if (!(signal[n - 1] < 0.0f && signal[n] >= 0.0f)) continue;
        last = interpolatedRisingCrossing(signal, n);
        if (crossings == 0) first = last;
        ++crossings;
    }
    if (crossings < 2) return std::nullopt;
    return static_cast<float>(static_cast<double>(crossings - 1) * SAMPLE_RATE_HZ_DOUBLE / (last - first));
}
}  // namespace fx::test
