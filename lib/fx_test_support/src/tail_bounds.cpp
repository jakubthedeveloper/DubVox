#include "tail_bounds.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>

#include "audio_signal.h"
#include "dsp/delay_line.h"
#include "fx_config.h"

namespace fx::test {
namespace {
constexpr double FLOOR = fx::audio::EXACT_ZERO_BELOW;
// A decay time is the time to fall by 60 dB, a factor of 10^-3.
constexpr double DECAY_DECADES = -3.0;
// The frame the tape delay's memory keeps for the rounding of the wobble's offset and the integer positions.
constexpr size_t WOBBLE_ROUNDING_FRAMES = 1;
// The second-order Butterworth poles of a high-pass or low-pass at a normalised corner: e^(+-j 3 pi / 4).
constexpr double BUTTERWORTH_POLE_ANGLE = 3.0 * PI / 4.0;
constexpr double MS_PER_SECOND = 1000.0;
// The one-pole high-pass (the input minus a low-pass) has an impulse response summing in magnitude to 2 (1 - G) < 2.
constexpr double HIGHPASS_PEAK_GAIN_BOUND = 2.0;

// One round of a line writes every cell of it once.
constexpr size_t oneRoundOfTheLine(size_t delayFrames) { return fx::dsp::DelayLine::framesToHold(delayFrames); }

double allpassLinePeak(double gain, double inputPeak) { return (1.0 + gain) * inputPeak; }

// An allpass passes on at most (1 + 2 g) times its input peak: |d - g x| with d at most (1 + g) times it.
double allpassOutputPeak(double gain, double inputPeak) { return (1.0 + 2.0 * std::fabs(gain)) * inputPeak; }

// The longest group delay of a Schroeder allpass of M frames: M (1 + |g|) / (1 - |g|), at its poles' frequencies.
double allpassLongestGroupDelay(size_t delayFrames, double gain) {
    return static_cast<double>(delayFrames) * (1.0 + std::fabs(gain)) / (1.0 - std::fabs(gain));
}

// The per-frame fall, as a natural log, of an allpass's own ring: g per pass of M frames.
double allpassRingLogPerFrame(size_t delayFrames, double gain) {
    return std::log(std::fabs(gain)) / static_cast<double>(delayFrames);
}

// The tank cycle of the plate: every delay and allpass of both branches.
double plateCycleFrames() {
    double frames = 0.0;
    for (size_t branch = 0; branch < fx::plate::PLATE_BRANCHES; ++branch) {
        frames += static_cast<double>(fx::plate::PLATE_MODULATED_ALLPASS_FRAMES[branch] +
                                      fx::plate::PLATE_FIRST_DELAY_FRAMES[branch] +
                                      fx::plate::PLATE_TANK_ALLPASS_FRAMES[branch] +
                                      fx::plate::PLATE_SECOND_DELAY_FRAMES[branch]);
    }
    return frames;
}

// g = 10^(-1.5 L / (fs T60)): the cycle passes it twice and falls by 10^(-3) in T60 (Moorer's rule on the tank).
double plateDecayGain(double decaySeconds) {
    return std::pow(10.0, DECAY_DECADES / 2.0 * plateCycleFrames() / (SAMPLE_RATE_HZ_DOUBLE * decaySeconds));
}

// Dattorro's decay diffusion 2: the decay gain plus a step, between a floor and a ceiling.
double plateDecayDiffusion2(double decay) {
    return std::clamp(decay + static_cast<double>(fx::plate::PLATE_DECAY_DIFFUSION_2_ABOVE_DECAY),
                      static_cast<double>(fx::plate::PLATE_DECAY_DIFFUSION_2_MIN),
                      static_cast<double>(fx::plate::PLATE_DECAY_DIFFUSION_2_MAX));
}

size_t modulatedAllpassLongestFrames(size_t branch) {
    return fx::plate::PLATE_MODULATED_ALLPASS_FRAMES[branch] + fx::plate::PLATE_MODULATION_EXCURSION_FRAMES;
}

// The input stages in series, from the plate's input to the tank: the frames until the diffused input is exact 0,
// and the peak it can reach before.
struct InputStages {
    size_t frames;
    double diffusedPeak;
};

InputStages plateInputStages(double inputPeak) {
    const double bandwidthLoss = 1.0 - static_cast<double>(fx::plate::PLATE_BANDWIDTH);
    const double highpassPeak = HIGHPASS_PEAK_GAIN_BOUND * inputPeak;
    size_t frames = onePoleFramesToExactZero(fx::plate::PLATE_INPUT_HIGHPASS_HZ, inputPeak) +
                    framesToFallBelow(highpassPeak, bandwidthLoss, 1) + 1;
    double peak = highpassPeak;
    for (size_t i = 0; i < fx::plate::PLATE_INPUT_DIFFUSER_FRAMES.size(); ++i) {
        const double gain = static_cast<double>(fx::plate::PLATE_INPUT_DIFFUSER_GAINS[i]);
        frames += allpassFramesToExactZero(fx::plate::PLATE_INPUT_DIFFUSER_FRAMES[i], gain, peak);
        peak = allpassOutputPeak(gain, peak);
    }
    return {frames, peak};
}

// The tank with zero input, from its content bound: the slowest per-frame fall of the cycle and the allpass rings,
// then one round of every line.
size_t plateTankFramesToExactZero(double decaySeconds, double diffusedPeak) {
    const double decay = plateDecayGain(decaySeconds);
    const double diffusion1 = static_cast<double>(fx::plate::PLATE_DECAY_DIFFUSION_1);
    const double diffusion2 = plateDecayDiffusion2(decay);
    double longestCycle = 0.0;
    double slowestLogPerFrame = -std::numeric_limits<double>::infinity();
    size_t linesRound = 0;
    for (size_t branch = 0; branch < fx::plate::PLATE_BRANCHES; ++branch) {
        const size_t modulated = modulatedAllpassLongestFrames(branch);
        const size_t allpass = fx::plate::PLATE_TANK_ALLPASS_FRAMES[branch];
        longestCycle += static_cast<double>(fx::plate::PLATE_FIRST_DELAY_FRAMES[branch] +
                                            fx::plate::PLATE_SECOND_DELAY_FRAMES[branch]) +
                        allpassLongestGroupDelay(modulated, diffusion1) +
                        allpassLongestGroupDelay(allpass, diffusion2);
        slowestLogPerFrame = std::max({slowestLogPerFrame, allpassRingLogPerFrame(modulated, diffusion1),
                                       allpassRingLogPerFrame(allpass, diffusion2)});
        linesRound += oneRoundOfTheLine(modulated) + oneRoundOfTheLine(fx::plate::PLATE_FIRST_DELAY_FRAMES[branch]) +
                      oneRoundOfTheLine(allpass) + oneRoundOfTheLine(fx::plate::PLATE_SECOND_DELAY_FRAMES[branch]);
    }
    slowestLogPerFrame = std::max(slowestLogPerFrame, 2.0 * std::log(decay) / longestCycle);
    const double contentPeak = diffusedPeak * (1.0 + 2.0 * diffusion1) * (1.0 + 2.0 * diffusion2) / (1.0 - decay);
    return framesToFallBelow(contentPeak, std::exp(slowestLogPerFrame), 1) + linesRound;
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

double svfPoleRadius(float cornerHz) {
    const double g = std::tan(PI * static_cast<double>(cornerHz) / SAMPLE_RATE_HZ_DOUBLE);
    const std::complex<double> gs = g * std::polar(1.0, BUTTERWORTH_POLE_ANGLE);
    return std::abs((1.0 + gs) / (1.0 - gs));
}

size_t svfFramesToExactZero(float cornerHz, double inputPeak) {
    return framesToFallBelow(SVF_STATE_BOUND_PER_INPUT_PEAK * inputPeak, svfPoleRadius(cornerHz), 1) + 1;
}

size_t toneFramesToExactZero(double inputPeak) {
    const double smoothingFrames =
        std::ceil(static_cast<double>(fx::tone::TONE_SMOOTHING_MS) * SAMPLE_RATE_HZ_DOUBLE / MS_PER_SECOND);
    return static_cast<size_t>(smoothingFrames) + static_cast<size_t>(fx::tone::TONE_COEFFICIENT_FRAMES) +
           svfFramesToExactZero(fx::tone::TONE_AT_KNOB_MIN_HZ, inputPeak);
}

size_t allpassFramesToExactZero(size_t delayFrames, double gain, double inputPeak) {
    return framesToFallBelow(allpassLinePeak(gain, inputPeak), gain, delayFrames) + oneRoundOfTheLine(delayFrames);
}

size_t plateFramesToExactZero(double decaySeconds, double inputPeak) {
    const InputStages input = plateInputStages(inputPeak);
    return input.frames + plateTankFramesToExactZero(decaySeconds, input.diffusedPeak);
}

size_t wobblingDelayFrames(size_t delayFrames, double wobbleDepthSum) {
    return static_cast<size_t>(std::ceil(static_cast<double>(delayFrames) / (1.0 - wobbleDepthSum))) +
           WOBBLE_ROUNDING_FRAMES;
}

size_t withTailMargin(size_t frames) {
    return static_cast<size_t>(std::ceil(TAIL_TIME_MARGIN * static_cast<double>(frames)));
}
}  // namespace fx::test
