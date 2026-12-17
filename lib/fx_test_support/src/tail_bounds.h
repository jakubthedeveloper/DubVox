#pragma once
#include <cstddef>

namespace fx::test {
// Provable upper bounds on how long the core's recursive blocks take, after their input stops, to hold and give only
// exact zeros (fx::audio::EXACT_ZERO_BELOW). Computed in double from the formulas, independently of the core, so a
// test can say "exactly 0 from here on" without a magic number. Every bound is the frame count itself; a test adds
// its margin with withTailMargin.

// Float rounding (a few parts in 1e7 per step or pass), a damping low-pass reaching back into the pass before (about
// 1 % on the time) and the plate's modulated delays (PLATE_MODULATION_EXCURSION_FRAMES either way of thousands) are not
// in the bounds; half as long again covers them many times over.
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

// Allpass: its line takes (1 - g^2) x + g w[-M], so it holds at most (1 + g) peak and with zero input falls by
// exactly g per pass of M frames. Then one round of the line writes every cell as exact 0, and the output (delayed
// minus g times a zero input) is 0.
size_t allpassFramesToExactZero(size_t delayFrames, double gain, double inputPeak);

// The plate at a decay time (within PLATE_SHORTEST_DECAY_S..PLATE_LONGEST_DECAY_S): its input stages, then its tank,
// then the high-cut on its output.
// The decay glides (T15b) and never passes its target, so while it moves the bound holds for the longer of the decays
// it moves between: a decay still gliding up from a short one when the input stops ends within the long one's bound,
// not the short one's.
// From formulas of its own over fx::plate, not the core's code; it shares only the tank cycle's length with the core
// (PlateReverb::tankCycleFrames, the sum of the configured lengths). The input stages are provable bounds, the tank's
// content and fall are estimates checked against measurement (the plate's tails end at about half of the bound and a
// reference tank in double falls faster than the bound assumes), not proofs.
size_t plateFramesToExactZero(double decaySeconds, double inputPeak);

// The plate's input stages in series, each ending its tail with zero input once all before it are silent: the
// high-pass (a one-pole whose output is at most 2 times its input peak), the bandwidth low-pass (y = b x + (1 - b)
// y[-1]: its state is at most its input peak and falls by 1 - b per sample) and the four diffusers. The frames until
// the diffused input is exact 0.
size_t plateInputFramesToExactZero(double inputPeak);

// The most the diffused input reaches: the high-pass's 2 times the input peak, then (1 + 2 g) per diffuser (an allpass
// passes on at most that times its input peak).
double plateDiffusedPeakBound(double inputPeak);

// A margin of the test-side bound, not a tuning of the plate: the plate never reads it. The longest tank cycle is an
// estimate, and the tank's slowest modes (near DC) fall slower than decay^2 per estimated cycle at short decays: in a
// reference tank in double 3 % slower at 0.4 s (test_tail_bounds), by an analysis of the tank's poles up to 6 % at
// 0.55 s and 8 % at 0.4 s. Taking the cycle this much longer covers them with room.
inline constexpr double PLATE_CYCLE_SAFETY_FACTOR = 1.3;

// The slowest fall per frame the tank's bound assumes, an estimate checked against measurement: decay^2 per tank cycle,
// a cycle taking at most the tank's longest group delay times PLATE_CYCLE_SAFETY_FACTOR (both delays of each branch,
// and each allpass of M frames and gain g delays some frequencies by M (1 + g) / (1 - g), the modulated ones at their
// longest delay); where an allpass's own ring (g per M frames) is slower, that ring.
double plateTankFallPerFrame(double decaySeconds);

// The most the tank's content reaches: the diffused peak, through both allpasses of a branch ((1 + 2 g1) (1 + 2 g2)),
// over 1 - decay (each branch end feeds the other through the decay gain). An estimate checked against measurement.
double plateTankContentPeakBound(double decaySeconds, double diffusedPeak);

// The tank, with zero input, from the diffused peak: its content, at most plateTankContentPeakBound, falls by
// plateTankFallPerFrame. Then one round of every tank line writes exact zeros everywhere, and every tap reads 0.
size_t plateTankFramesToExactZero(double decaySeconds, double diffusedPeak);

// The most the summed taps reach, from the tank's content bound: PLATE_OUTPUT_GAIN times the sum of the taps' scales
// (1 on a delay, at most 1 / (1 - d^2) on an allpass, d at PLATE_DECAY_DIFFUSION_2_MAX).
double plateTapSumPeakBound(double contentPeak);

// The high-cut on the output (a one-pole low-pass at PLATE_HIGH_CUT_HZ, below a quarter of the sample rate), once every
// tap reads 0: its state is a convex mix of its inputs, so at most the summed taps' peak, and falls as
// onePoleFramesToExactZero says. 0 when it is off.
size_t plateOutputFramesToExactZero(double tapSumPeak);

// The frames between the heads of a tape delay of `delayFrames` when wow and flutter slow the tape by up to
// `wobbleDepthSum` (a share of the speed): at a speed v (1 - s) the tape between the heads spans D / (1 - s) frames,
// rounded up, plus a frame for the rounding of the wobble's offset and the integer tape positions.
size_t wobblingDelayFrames(size_t delayFrames, double wobbleDepthSum);

// `frames` times TAIL_TIME_MARGIN, rounded up.
size_t withTailMargin(size_t frames);
}  // namespace fx::test
