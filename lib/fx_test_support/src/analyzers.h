#pragma once
#include <cstddef>
#include <optional>

#include "audio_signal.h"

namespace fx::test {
// The decay time is the time a sound takes to fall by this much (T60).
inline constexpr float DECAY_TIME_FALL_DB = 60.0f;
// The window length of the decay-time measurement, and how far its signal has to fade.
inline constexpr float DECAY_WINDOW_SECONDS = 0.05f;
inline constexpr float DECAY_REQUIRED_FADE_DB = 60.0f;
// The part of the energy decay curve that the decay-time line is fitted to.
inline constexpr float DECAY_FIT_START_DB = -5.0f;
inline constexpr float DECAY_FIT_END_DB = -35.0f;

// All analyzers accept an empty signal: the float ones give 0, the optional ones no value.

float peak(const Signal& signal);
float rms(const Signal& signal);
float dcOffset(const Signal& signal);
bool containsNanOrInf(const Signal& signal);
// True when a sample is a denormal: not exactly 0 and smaller in magnitude than the smallest normal float (FLT_MIN).
bool containsSubnormal(const Signal& signal);

// The amplitude of the sine component at one frequency, over the whole Hann-windowed signal.
// A sine of amplitude A at that frequency measures A. Signals under 3 frames measure 0.
float amplitudeAt(const Signal& signal, float frequencyHz);
// The same for a signal at another sample rate (a decimated control signal, for example).
float amplitudeAt(const Signal& signal, float frequencyHz, double sampleRateHz);

// What happened to one frequency between `input` and `output`, in dB. The input must contain it.
float gainDbAt(const Signal& input, const Signal& output, float frequencyHz);

// The signal through a one-pole low-pass at `cornerHz`, a measuring filter of the tests' own: the impulse-invariant
// image of an RC low-pass, y += (1 - e^(-2 pi fc / fs)) (x - y), from rest. Gain 1 at DC, -3 dB at the corner for
// corners far below fs / 2.
Signal lowpassed(const Signal& signal, float cornerHz);

// The first frame whose absolute value is above `threshold`.
std::optional<size_t> firstArrival(const Signal& signal, float threshold);

// The time a fading sound takes to drop by 60 dB (T60), from the Schroeder energy decay curve.
// No value for silence, for signals shorter than two windows, and for signals whose last
// window is not at least DECAY_REQUIRED_FADE_DB below their loudest one.
std::optional<float> decayTimeSeconds(const Signal& signal);

// The frequency of a periodic signal without DC, from its interpolated rising zero crossings.
std::optional<float> pitchHz(const Signal& signal);
}  // namespace fx::test
