#include "tail_bounds.h"

#include <algorithm>
#include <cmath>

#include "audio_signal.h"
#include "dsp/delay_line.h"
#include "fx_config.h"

namespace fx::test {
namespace {
constexpr double FLOOR = fx::audio::EXACT_ZERO_BELOW;
// A decay time is the time to fall by 60 dB, a factor of 10^-3.
constexpr double DECAY_DECADES = -3.0;
constexpr double MS_PER_SECOND = 1000.0;
// The frame the tape delay's memory keeps for the rounding of the wobble's offset and the integer positions.
constexpr size_t WOBBLE_ROUNDING_FRAMES = 1;

// One round of a line writes every cell of it once.
constexpr size_t oneRoundOfTheLine(size_t delayFrames) { return fx::dsp::DelayLine::framesToHold(delayFrames); }

double combLinePeak(double feedback, double inputPeak) { return inputPeak / (1.0 - feedback); }

double allpassLinePeak(double gain, double inputPeak) { return (1.0 + gain) * inputPeak; }

// g = 10^(-3 M / (fs T60)) (Moorer, "About this reverberation business", 1979), as the plate sets it.
double moorerFeedback(size_t combFrames, double decaySeconds) {
    return std::pow(10.0, DECAY_DECADES * static_cast<double>(combFrames) / (SAMPLE_RATE_HZ_DOUBLE * decaySeconds));
}
}  // namespace

size_t framesToFallBelow(double peakBound, double gainPerPass, size_t passFrames) {
    if (peakBound < FLOOR) return 0;
    const double passes = std::ceil(std::log(FLOOR / peakBound) / std::log(gainPerPass));
    return static_cast<size_t>(std::max(passes, 0.0)) * passFrames;
}

size_t onePoleFramesToExactZero(float cornerHz, double inputPeak) {
    const double g = std::tan(PI * static_cast<double>(cornerHz) / SAMPLE_RATE_HZ_DOUBLE);
    return framesToFallBelow(inputPeak, (1.0 - g) / (1.0 + g), 1) + 1;
}

size_t combFramesToExactZero(size_t delayFrames, double feedback, double inputPeak) {
    return framesToFallBelow(combLinePeak(feedback, inputPeak), feedback, delayFrames) + oneRoundOfTheLine(delayFrames);
}

size_t allpassFramesToExactZero(size_t delayFrames, double gain, double inputPeak) {
    return framesToFallBelow(allpassLinePeak(gain, inputPeak), gain, delayFrames) + oneRoundOfTheLine(delayFrames);
}

size_t plateFramesToExactZero(double decaySeconds, double inputPeak) {
    size_t combsFrames = 0;
    double combOutputSum = 0.0;
    for (size_t combFrames : fx::plate::PLATE_COMB_FRAMES) {
        const double feedback = moorerFeedback(combFrames, decaySeconds);
        combsFrames = std::max(combsFrames, combFramesToExactZero(combFrames, feedback, inputPeak));
        combOutputSum += combLinePeak(feedback, inputPeak);
    }
    size_t total = combsFrames;
    double allpassInputPeak = combOutputSum / static_cast<double>(fx::plate::PLATE_COMB_FRAMES.size());
    const double gain = static_cast<double>(fx::plate::PLATE_ALLPASS_GAIN);
    for (size_t allpassFrames : fx::plate::PLATE_ALLPASS_FRAMES) {
        total += allpassFramesToExactZero(allpassFrames, gain, allpassInputPeak);
        allpassInputPeak *= 1.0 + 2.0 * gain;
    }
    return total;
}

size_t wobblingDelayFrames(size_t delayFrames, double wobbleDepthSum) {
    return static_cast<size_t>(std::ceil(static_cast<double>(delayFrames) / (1.0 - wobbleDepthSum))) +
           WOBBLE_ROUNDING_FRAMES;
}

size_t gateReleaseFrames(double peak) {
    const double releaseFrames =
        static_cast<double>(fx::delay::HISS_GATE_RELEASE_MS) * SAMPLE_RATE_HZ_DOUBLE / MS_PER_SECOND;
    return framesToFallBelow(peak, std::exp(-LN_OF_ONE_HUNDRED / releaseFrames), 1) + 1;
}

size_t withTailMargin(size_t frames) {
    return static_cast<size_t>(std::ceil(TAIL_TIME_MARGIN * static_cast<double>(frames)));
}
}  // namespace fx::test
