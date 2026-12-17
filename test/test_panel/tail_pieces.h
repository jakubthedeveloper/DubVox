#pragma once
#include <cstddef>

#include "effects/tape_character.h"
#include "fx_config.h"
#include "tail_bounds.h"

// The pieces the panel tests compose a tail bound from (with the helpers of tail_bounds.h), shared by the tests that
// derive how long the box takes to fall silent.
namespace fx::test_panel {
// Transient overshoot of the loop filters on a sample peak (+20 dB), kept from T7: the filters only cut, so the passes
// fall in energy by the feedback, and a sample peak can sit above that fall by little (the high-pass impulse response
// sums in magnitude to 2 (1 - G) < 2). The tails measured in T9a end well inside the bound it gives.
inline constexpr double LOOP_TRANSIENT_ALLOWANCE = 10.0;

// TIME_GLIDE_MS, SEND_SMOOTHING_MS and FEEDBACK_SMOOTHING_MS each mean "the time to reach the target within 1 %". The
// TIME glide is a one-pole, tau = T / 4.6: ln(1 / EXACT_ZERO_BELOW) is 34.5 tau = 7.5 T, and it flushes to an exact
// zero by then. SEND and FEEDBACK glide in two stages (T16a), each a one-pole with tau = T / 6.638 (the root of
// (1 + x) e^-x = 0.01): the first stage flushes to exact 0 after 34.5 of its tau, the second, never above its start,
// 34.5 tau later, 10.4 T in all from a start of 1 (from CHAOS_FEEDBACK_MAX, ln 1.1 = 0.1 tau more per stage). This
// many T is far above both, so it is a safe upper bound under that meaning.
inline constexpr float TIMES_OF_CONFIGURED_TIME_TO_EXACT_ZERO = 40.0f;

// TONE never boosts any frequency, but a sample peak can still grow, by up to fx::tone::TONE_PEAK_GAIN_BOUND.
inline constexpr double TONE_PEAK_GAIN_BOUND = static_cast<double>(fx::tone::TONE_PEAK_GAIN_BOUND);

// The send high-pass (input minus a one-pole low-pass) has an impulse response summing in magnitude to 2 (1 - G) < 2.
inline constexpr double SEND_HIGHPASS_PEAK_GAIN_BOUND = 2.0;

// T9c: wow and flutter slow the tape by up to the depth sum of the configured character, so the last repeat may leave
// up to D / (1 - s) frames after it was recorded, plus a frame of rounding.
inline size_t configuredWobblingDelayFrames(size_t delayFrames) {
    const double depthSum = static_cast<double>(fx::effects::TapeCharacter::configured().wobbleDepthSum());
    return fx::test::wobblingDelayFrames(delayFrames, depthSum);
}
}  // namespace fx::test_panel
