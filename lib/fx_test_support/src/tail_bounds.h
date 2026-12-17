#pragma once
#include <cstddef>

namespace fx::test {
// Provable upper bounds on how long the core's recursive blocks take, after their input stops, to hold and give only
// exact zeros (fx::audio::EXACT_ZERO_BELOW). Computed in double from the formulas, independently of the core, so a
// test can say "exactly 0 from here on" without a magic number. Every bound is the frame count itself; a test adds
// its margin with withTailMargin.

// Float rounding (a few parts in 1e7 per step or pass) and the comb's damping low-pass reaching back into the pass
// before (about 1 % on the time) are not in the bounds; half as long again covers both many times over.
inline constexpr double TAIL_TIME_MARGIN = 1.5;

// The frames of whole passes a value starting at most at `peakBound` and falling by at most `gainPerPass` (0..1)
// each pass of `passFrames` needs to fall below EXACT_ZERO_BELOW. 0 when it is below already.
size_t framesToFallBelow(double peakBound, double gainPerPass, size_t passFrames);

// OnePoleLowpass at `cornerHz` (below fs / 4): with zero input its state falls by exactly (1 - g) / (1 + g) per
// sample, g = tan(pi fc / fs), from at most the input peak (for g <= 1 the update is a convex mix of state and
// input). Once the state is flushed the next output is 0: one sample more.
size_t onePoleFramesToExactZero(float cornerHz, double inputPeak);

// fx::dsp::Svf (the TPT Butterworth): its two states together hold at most about 2.05 times the input peak (the
// summed magnitudes of their impulse responses at the lowest TONE corner, 0.95 and 1.09), and with zero input their
// sum can sit above the fall of the pole radius by up to about 2.6 (the two-pole's eigenvectors are not orthogonal).
// This covers both; it costs a few hundred frames at 40 Hz.
inline constexpr double SVF_STATE_BOUND_PER_INPUT_PEAK = 8.0;

// The pole radius of Svf at `cornerHz`: the bilinear image z = (1 + g s) / (1 - g s) of the Butterworth poles
// s = e^(+-j 3 pi / 4), g = tan(pi fc / fs) (Zavalishin, The Art of VA Filter Design, ch. 3). With zero input the
// states fall by it per sample.
double svfPoleRadius(float cornerHz);

// Svf at `cornerHz` or above: its states fall from SVF_STATE_BOUND_PER_INPUT_PEAK times the input peak below
// EXACT_ZERO_BELOW, are flushed as a pair, and the next output is 0: one sample more.
size_t svfFramesToExactZero(float cornerHz, double inputPeak);

// ToneFilter: its corner, stepped every TONE_COEFFICIENT_FRAMES, is within 1 % of where it goes after
// TONE_SMOOTHING_MS and one step; from then on it is at least TONE_AT_KNOB_MIN_HZ, whose Svf bound follows. The
// output blends the input (0) with the high-pass, so it is 0 with it. The corner is never below the lowest, so the
// Svf bound alone would do; the smoothing time and the step are conservative headroom for a corner still gliding.
size_t toneFramesToExactZero(double inputPeak);

// DampedComb: its line holds at most peak / (1 - g). With zero input the line takes g times the damping low-pass
// output, and that low-pass has gain 1 at DC and an all-positive response, so every M + J frames fall by at most
// g + d^J (1 - g): about g for J around 10 at d = 0.2, so the true time is about 1 % above passes * M (covered by the
// margin). Then one round of the line (framesToHold(M)) writes every cell as exact 0.
size_t combFramesToExactZero(size_t delayFrames, double feedback, double inputPeak);

// Allpass: its line takes (1 - g^2) x + g w[-M], so it holds at most (1 + g) peak and with zero input falls by
// exactly g per pass of M frames. Then one round of the line writes every cell as exact 0, and the output (delayed
// minus g times a zero input) is 0.
size_t allpassFramesToExactZero(size_t delayFrames, double gain, double inputPeak);

// The rough plate at a decay time: each comb with the Moorer feedback 10^(-3 M / (fs T60)), all in parallel (the
// slowest counts); then the allpasses in series, each with zero input once all before it are silent. The first one
// gets the average of the comb outputs (each at most its line peak); an allpass passes on at most (1 + 2 g) times its
// input peak (delayed - g x). Exact zeros in every buffer cell and at the output after this.
size_t plateFramesToExactZero(double decaySeconds, double inputPeak);

// The frames between the heads of a tape delay of `delayFrames` when wow and flutter slow the tape by up to
// `wobbleDepthSum` (a share of the speed): at a speed v (1 - s) the tape between the heads spans D / (1 - s) frames,
// rounded up, plus a frame for the rounding of the wobble's offset and the integer tape positions.
size_t wobblingDelayFrames(size_t delayFrames, double wobbleDepthSum);

// `frames` times TAIL_TIME_MARGIN, rounded up.
size_t withTailMargin(size_t frames);
}  // namespace fx::test
