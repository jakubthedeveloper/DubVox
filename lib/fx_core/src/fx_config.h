#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

static_assert(__cplusplus >= 201703L, "The FX core needs C++17");

namespace fx::audio {
inline constexpr int SAMPLE_RATE_HZ = 44100;
static_assert(SAMPLE_RATE_HZ >= 22050 && SAMPLE_RATE_HZ <= 96000,
              "SAMPLE_RATE_HZ must be between 22050 and 96000");

// Frames per audio block. The panel controls reach the effects once per block, on the device
// and in the listening render alike.
inline constexpr int BLOCK_FRAMES = 64;
static_assert(BLOCK_FRAMES >= 16 && BLOCK_FRAMES <= 256, "BLOCK_FRAMES must be between 16 and 256");

// Not a tuning value: a value stored and fed back from one sample to the next is set to exactly 0 below this, of
// full scale (about -300 dBFS), so silent tails end in exact zeros instead of denormals. Far above the denormal range
// (below about 1.2e-38): a value at the floor times the smallest coefficient in the core (the plate's decay gain,
// itself flushed at this floor, so at least 1e-15) is still a normal float. 1e-6 is about -120 dBFS.
inline constexpr float EXACT_ZERO_BELOW = 1e-15f;
static_assert(EXACT_ZERO_BELOW >= 1e-20f && EXACT_ZERO_BELOW <= 1e-6f,
              "EXACT_ZERO_BELOW must be between 1e-20 and 1e-6");
// Not a tuning value: the highest corner a filter takes, as a share of the sample rate, so tan(pi fc / fs)
// stays finite and well away from its pole at fs / 2.
inline constexpr float HIGHEST_CORNER_PER_SAMPLE_RATE = 0.45f;
static_assert(HIGHEST_CORNER_PER_SAMPLE_RATE > 0.0f && HIGHEST_CORNER_PER_SAMPLE_RATE < 0.5f,
              "HIGHEST_CORNER_PER_SAMPLE_RATE must be above 0 and below 0.5 (tan has its pole at fs / 2)");
}  // namespace fx::audio

namespace fx::limiter {
// The two limiters (in the delay loop and on the wet output, spec section 6, "Protection") turn a loud signal down
// before it reaches the clips. They share the attack; each has its own threshold and release.
// The attack is how fast the gain moves: the time to arrive within 1 % (a one-pole). It must be long against a wave:
// at 5 ms (until 2026-12-25) the gain moved within every wave of a low note and with every beat between a voice's
// partials, which is heard as distortion.
inline constexpr float LIMITER_ATTACK_MS = 200.0f;
static_assert(LIMITER_ATTACK_MS >= 1.0f && LIMITER_ATTACK_MS <= 1000.0f,
              "LIMITER_ATTACK_MS must be between 1 and 1000");
// The release is how slowly the level comes back: the peak envelope falls to 1 % in this time.
inline constexpr float LIMITER_SHORTEST_RELEASE_MS = 50.0f;
inline constexpr float LIMITER_LONGEST_RELEASE_MS = 10000.0f;
// Not a tuning value: the held time is kept as this many peaks, so the hold ends at most this share late.
inline constexpr int LIMITER_HOLD_PARTS = 8;
static_assert(LIMITER_HOLD_PARTS >= 2 && LIMITER_HOLD_PARTS <= 32, "LIMITER_HOLD_PARTS must be between 2 and 32");
// The frames between two updates of the target gain (each may need a division). A divisor of the block.
inline constexpr int LIMITER_UPDATE_FRAMES = 16;
static_assert(LIMITER_UPDATE_FRAMES >= 1 && LIMITER_UPDATE_FRAMES <= 64 &&
                  fx::audio::BLOCK_FRAMES % LIMITER_UPDATE_FRAMES == 0,
              "LIMITER_UPDATE_FRAMES must be between 1 and 64 and a divisor of BLOCK_FRAMES");
// Not a tuning value: the loudest peak the envelope takes, so an infinity cannot hold the gain at 0 for good.
inline constexpr float LIMITER_LOUDEST_PEAK = 100.0f;
}  // namespace fx::limiter

namespace fx::delay {
// The delay time at each end of the TIME knob, on an exponential curve (equal ratio per turn) between them. Either
// may be the larger one: swapping them turns TIME into SPEED (long times at the minimum).
inline constexpr float TIME_AT_KNOB_MIN_MS = 50.0f;
static_assert(TIME_AT_KNOB_MIN_MS >= 10.0f && TIME_AT_KNOB_MIN_MS <= 3000.0f,
              "TIME_AT_KNOB_MIN_MS must be between 10 and 3000");
inline constexpr float TIME_AT_KNOB_MAX_MS = 1500.0f;
static_assert(TIME_AT_KNOB_MAX_MS >= 10.0f && TIME_AT_KNOB_MAX_MS <= 3000.0f,
              "TIME_AT_KNOB_MAX_MS must be between 10 and 3000");
static_assert(TIME_AT_KNOB_MIN_MS != TIME_AT_KNOB_MAX_MS, "the TIME knob must change the delay time");

// The SEND knob's curve (2026-12-19): the send gain rises fast at the start of the knob and slowly at the end, with a
// soft knee in the middle. The slope of the curve goes from the steep one to the flat one through a smoothstep
// centred on SEND_KNEE_CENTER and SEND_KNEE_HALF_WIDTH to each side of it; the curve is then scaled to end exactly
// at 1. The slope at the start is this many times the slope at the end (about 1.6 and 0.4 of a straight line at 4).
inline constexpr float SEND_CURVE_SLOPE_RATIO = 4.0f;
static_assert(SEND_CURVE_SLOPE_RATIO >= 1.0f && SEND_CURVE_SLOPE_RATIO <= 10.0f,
              "SEND_CURVE_SLOPE_RATIO must be between 1 (a straight line) and 10");
inline constexpr float SEND_KNEE_CENTER = 0.5f;
inline constexpr float SEND_KNEE_HALF_WIDTH = 0.25f;
static_assert(SEND_KNEE_HALF_WIDTH > 0.0f && SEND_KNEE_CENTER - SEND_KNEE_HALF_WIDTH >= 0.0f &&
                  SEND_KNEE_CENTER + SEND_KNEE_HALF_WIDTH <= 1.0f,
              "the knee of the SEND curve must lie inside the knob");

// The send gain with the pedal fully down; the pedal moves the send from here (down) to SEND (up). With SEND below
// this the pedal works in reverse.
inline constexpr float PEDAL_MIN = 0.0f;
static_assert(PEDAL_MIN >= 0.0f && PEDAL_MIN <= 1.0f, "PEDAL_MIN must be between 0 and 1");

// The most feedback in SONG, as loop gain: below 1, so the repeats always die out.
inline constexpr float SONG_FEEDBACK_MAX = 0.95f;
static_assert(SONG_FEEDBACK_MAX >= 0.5f && SONG_FEEDBACK_MAX <= 0.99f,
              "SONG_FEEDBACK_MAX must be between 0.5 and 0.99");
// The most feedback in CHAOS, as loop gain: above 1, so the delay can self-oscillate.
inline constexpr float CHAOS_FEEDBACK_MAX = 1.1f;
static_assert(CHAOS_FEEDBACK_MAX > 1.0f && CHAOS_FEEDBACK_MAX <= 1.5f,
              "CHAOS_FEEDBACK_MAX must be above 1 and at most 1.5");
// The part of the FEEDBACK knob, from the bottom, where SONG and CHAOS give the same feedback.
inline constexpr float FEEDBACK_SHARED_KNOB_RANGE = 0.8f;
static_assert(FEEDBACK_SHARED_KNOB_RANGE >= 0.5f && FEEDBACK_SHARED_KNOB_RANGE <= 0.95f,
              "FEEDBACK_SHARED_KNOB_RANGE must be between 0.5 and 0.95");
// The loop gain at the top of the shared part of the knob, on a straight line from 0 at the knob minimum. Below
// SONG_FEEDBACK_MAX, so the top part of the knob always rises in SONG.
inline constexpr float FEEDBACK_AT_SHARED_TOP = 0.8f;
static_assert(FEEDBACK_AT_SHARED_TOP > 0.0f && FEEDBACK_AT_SHARED_TOP < SONG_FEEDBACK_MAX,
              "FEEDBACK_AT_SHARED_TOP must be above 0 and below SONG_FEEDBACK_MAX");

// The corner of the high-pass that cuts the low end of the voice going into the delay.
inline constexpr float SEND_HIGHPASS_HZ = 80.0f;
static_assert(SEND_HIGHPASS_HZ >= 20.0f && SEND_HIGHPASS_HZ <= 300.0f, "SEND_HIGHPASS_HZ must be between 20 and 300");

// How long the tape speed takes to follow a TIME change (the glide), and the smoothing times of SEND, FEEDBACK and
// LEVEL. Each is the time to reach the target within 1 %. The TIME glide is a one-pole (tau = T / ln(100), about
// T / 4.6); SEND, FEEDBACK and LEVEL glide in two one-poles in a row (T16a), each stage with tau = T / 6.638, where
// (1 + x) e^-x = 0.01, so a change starts without a kink in its slope.
inline constexpr float TIME_GLIDE_MS = 300.0f;
static_assert(TIME_GLIDE_MS >= 20.0f && TIME_GLIDE_MS <= 2000.0f, "TIME_GLIDE_MS must be between 20 and 2000");
// 50 ms (each stage's tau about 7.5 ms) and not shorter: the test click detector is calibrated for gain changes with a
// time constant of 10 ms or more (set when this was a one-pole, tau 10.9 ms at 50 ms), so the lower bound stays where
// that calibration put it; the two-stage glide only starts gentler.
inline constexpr float SEND_SMOOTHING_MS = 50.0f;
// The lower bound of 50 ms for the three smoothing times follows from the same click detector calibration.
static_assert(SEND_SMOOTHING_MS >= 50.0f && SEND_SMOOTHING_MS <= 100.0f,
              "SEND_SMOOTHING_MS must be between 50 and 100");
inline constexpr float FEEDBACK_SMOOTHING_MS = 50.0f;
static_assert(FEEDBACK_SMOOTHING_MS >= 50.0f && FEEDBACK_SMOOTHING_MS <= 500.0f,
              "FEEDBACK_SMOOTHING_MS must be between 50 and 500");
// The smoothing of LEVEL, on the repeats after the loop; at least 50 ms for the same reason as SEND.
inline constexpr float LEVEL_SMOOTHING_MS = 50.0f;
static_assert(LEVEL_SMOOTHING_MS >= 50.0f && LEVEL_SMOOTHING_MS <= 500.0f,
              "LEVEL_SMOOTHING_MS must be between 50 and 500");

// The low-pass and the high-pass inside the feedback loop; they only cut. The low-pass is the tape's loss of highs:
// 4500 Hz chosen by ear on 2026-12-15 (T9c; 3500 was too dark, T9b had 6000). Confirmed by ear on the device on 2026-12-19: the
// repeats die at a good pace.
inline constexpr float DELAY_LOOP_LOWPASS_HZ = 4500.0f;
static_assert(DELAY_LOOP_LOWPASS_HZ >= 1000.0f && DELAY_LOOP_LOWPASS_HZ <= 18000.0f,
              "DELAY_LOOP_LOWPASS_HZ must be between 1000 and 18000");
inline constexpr float DELAY_LOOP_HIGHPASS_HZ = 100.0f;
static_assert(DELAY_LOOP_HIGHPASS_HZ >= 20.0f && DELAY_LOOP_HIGHPASS_HZ <= 500.0f,
              "DELAY_LOOP_HIGHPASS_HZ must be between 20 and 500");
// The clip on the feedback inside the loop (the tape's saturation, LOOP_SATURATION): it bounds a self-oscillating
// loop (CHAOS) below the ceiling, whichever its curve.
// This ceiling is the knee's, for TapeCharacter::none(); the box's cubic has DELAY_LOOP_SATURATION_CEILING.
inline constexpr float DELAY_LOOP_CLIP_CEILING = 0.9f;
static_assert(DELAY_LOOP_CLIP_CEILING > 0.0f && DELAY_LOOP_CLIP_CEILING <= 1.0f,
              "DELAY_LOOP_CLIP_CEILING must be above 0 and at most 1");
// The knee of the T9a soft clip (LoopSaturation::Knee): the identity below it, a tanh bend above it.
inline constexpr float DELAY_LOOP_CLIP_KNEE = 0.5f;
// The soft clip's precondition: from half the ceiling up, ceiling - knee is exact in float (Sterbenz lemma), so the
// bend ends exactly at the ceiling and never above it.
static_assert(DELAY_LOOP_CLIP_KNEE >= DELAY_LOOP_CLIP_CEILING / 2.0f && DELAY_LOOP_CLIP_KNEE < DELAY_LOOP_CLIP_CEILING,
              "DELAY_LOOP_CLIP_KNEE must be at least half of DELAY_LOOP_CLIP_CEILING and below it");
static_assert(DELAY_LOOP_CLIP_KNEE + (DELAY_LOOP_CLIP_CEILING - DELAY_LOOP_CLIP_KNEE) <= DELAY_LOOP_CLIP_CEILING,
              "the loop soft clip must end at or below DELAY_LOOP_CLIP_CEILING in float");
// The limiter on the feedback, before the loop clip: a loop that builds up is turned down to this peak, of full scale,
// so the tape's saturation only colours it. Not in TapeCharacter::none().
inline constexpr float DELAY_LOOP_LIMITER_THRESHOLD = 0.5f;
static_assert(DELAY_LOOP_LIMITER_THRESHOLD >= 0.1f && DELAY_LOOP_LIMITER_THRESHOLD < DELAY_LOOP_CLIP_CEILING,
              "DELAY_LOOP_LIMITER_THRESHOLD must be between 0.1 and below DELAY_LOOP_CLIP_CEILING");
// The loop's limiter holds the peak for one pass of the loop, so a note that goes round finds the gain it left. Only
// then the envelope falls, fast: a gain that stayed low would mute a short loop for seconds.
inline constexpr float DELAY_LOOP_LIMITER_RELEASE_MS = 100.0f;
static_assert(DELAY_LOOP_LIMITER_RELEASE_MS >= fx::limiter::LIMITER_SHORTEST_RELEASE_MS &&
                  DELAY_LOOP_LIMITER_RELEASE_MS <= fx::limiter::LIMITER_LONGEST_RELEASE_MS,
              "DELAY_LOOP_LIMITER_RELEASE_MS must be between the shortest and the longest release");
// The ceiling of the cubic, the tape's saturation in the box. The curve bends everything, by the square of the level
// over this, on every pass: at 0.9 (until 2026-12-25) about 1 % a pass at the limiter's threshold, at 2 a fifth of
// that.
// Above full scale on purpose: the line is float, and the output stage keeps the wet signal under OUTPUT_CEILING.
inline constexpr float DELAY_LOOP_SATURATION_CEILING = 2.0f;
static_assert(DELAY_LOOP_SATURATION_CEILING > DELAY_LOOP_LIMITER_THRESHOLD && DELAY_LOOP_SATURATION_CEILING <= 4.0f,
              "DELAY_LOOP_SATURATION_CEILING must be above DELAY_LOOP_LIMITER_THRESHOLD and at most 4");
// The gain of the delay repeats with LEVEL at its maximum. At most 1: LEVEL never boosts.
inline constexpr float DELAY_LEVEL_MAX = 1.0f;
static_assert(DELAY_LEVEL_MAX >= 0.1f && DELAY_LEVEL_MAX <= 1.0f, "DELAY_LEVEL_MAX must be between 0.1 and 1");
// The LEVEL knob is an audio taper: DELAY_LEVEL_MAX * LEVEL ^ this. 1 is a straight line; 2 gives about -12 dB at half
// the knob.
inline constexpr float LEVEL_CURVE_EXPONENT = 2.0f;
static_assert(LEVEL_CURVE_EXPONENT >= 1.0f && LEVEL_CURVE_EXPONENT <= 4.0f,
              "LEVEL_CURVE_EXPONENT must be between 1 and 4");

// ---- The tape character (T9c): wow, flutter and drift, and the loop saturation (one repeat sound, no panel control).
// Wow and flutter: a relative deviation of the tape speed (0.002 is 0.2 %, about 3.5 cents), added to the position
// step of the motor, the sum of a slow sine (wow), a faster one (flutter) and low-passed noise (drift).
// The bound on the sum of the three depths. It sizes the delay memory's headroom: at a speed (1 - this) the longest
// delay takes 1 / (1 - this) as many frames.
inline constexpr float TAPE_WOBBLE_MAX_DEPTH = 0.01f;
static_assert(TAPE_WOBBLE_MAX_DEPTH >= 0.001f && TAPE_WOBBLE_MAX_DEPTH <= 0.05f,
              "TAPE_WOBBLE_MAX_DEPTH must be between 0.001 and 0.05");
inline constexpr float WOW_DEPTH = 0.002f;
static_assert(WOW_DEPTH >= 0.0f && WOW_DEPTH <= TAPE_WOBBLE_MAX_DEPTH,
              "WOW_DEPTH must be between 0 and TAPE_WOBBLE_MAX_DEPTH");
inline constexpr float WOW_RATE_HZ = 0.6f;
static_assert(WOW_RATE_HZ >= 0.05f && WOW_RATE_HZ <= 4.0f, "WOW_RATE_HZ must be between 0.05 and 4");
inline constexpr float FLUTTER_DEPTH = 0.0005f;
static_assert(FLUTTER_DEPTH >= 0.0f && FLUTTER_DEPTH <= TAPE_WOBBLE_MAX_DEPTH,
              "FLUTTER_DEPTH must be between 0 and TAPE_WOBBLE_MAX_DEPTH");
inline constexpr float FLUTTER_RATE_HZ = 8.0f;
static_assert(FLUTTER_RATE_HZ >= 4.0f && FLUTTER_RATE_HZ <= 30.0f, "FLUTTER_RATE_HZ must be between 4 and 30");
// The random part: it makes the wow irregular, so no two repeats are alike.
inline constexpr float WOBBLE_DRIFT_DEPTH = 0.001f;
static_assert(WOBBLE_DRIFT_DEPTH >= 0.0f && WOBBLE_DRIFT_DEPTH <= TAPE_WOBBLE_MAX_DEPTH,
              "WOBBLE_DRIFT_DEPTH must be between 0 and TAPE_WOBBLE_MAX_DEPTH");
// The corner of the drift's low-pass.
inline constexpr float WOBBLE_DRIFT_HZ = 1.5f;
static_assert(WOBBLE_DRIFT_HZ >= 0.1f && WOBBLE_DRIFT_HZ <= 10.0f, "WOBBLE_DRIFT_HZ must be between 0.1 and 10");
static_assert(WOW_DEPTH + FLUTTER_DEPTH + WOBBLE_DRIFT_DEPTH <= TAPE_WOBBLE_MAX_DEPTH,
              "the wow, flutter and drift depths must add up to at most TAPE_WOBBLE_MAX_DEPTH");
// Not tuning values: the rates the delay keeps any wow, flutter or drift setting between (NaN gives the lowest).
inline constexpr float TAPE_WOBBLE_RATE_LOWEST_HZ = 0.05f;
inline constexpr float TAPE_WOBBLE_RATE_HIGHEST_HZ = 30.0f;
static_assert(TAPE_WOBBLE_RATE_LOWEST_HZ > 0.0f && TAPE_WOBBLE_RATE_LOWEST_HZ <= WOW_RATE_HZ,
              "TAPE_WOBBLE_RATE_LOWEST_HZ must be above 0 and not above WOW_RATE_HZ");
static_assert(TAPE_WOBBLE_RATE_HIGHEST_HZ >= FLUTTER_RATE_HZ && TAPE_WOBBLE_RATE_HIGHEST_HZ <= 30.0f,
              "TAPE_WOBBLE_RATE_HIGHEST_HZ must be between FLUTTER_RATE_HZ and 30");
// The seed of the drift's noise, so renders and tests repeat exactly.
inline constexpr uint32_t TAPE_WOBBLE_SEED = 0x2545F491u;
static_assert(TAPE_WOBBLE_SEED != 0u, "TAPE_WOBBLE_SEED must not be 0 (xorshift would stay at 0)");

// The curve of the loop clip, the tape's saturation; each is odd, 0 at 0, slope at most 1 and never above
// its ceiling. Cubic is the device's (chosen by ear on 2026-12-15, T9c): a soft third harmonic on every repeat, much
// softer since 2026-12-25 (DELAY_LOOP_SATURATION_CEILING). Knee is the T9a loop clip (DELAY_LOOP_CLIP_KNEE), kept only
// for TapeCharacter::none(), so the delay without
// a tape character stays the T9b delay (but for T16a's two-stage gain glides). Declared here, not in the effects, so
// this file includes no effects header.
enum class LoopSaturation { Knee, Cubic };
inline constexpr LoopSaturation LOOP_SATURATION = LoopSaturation::Cubic;
static_assert(LOOP_SATURATION == LoopSaturation::Cubic,
              "LOOP_SATURATION must be the cubic: the knee is only for the delay without a tape character");
}  // namespace fx::delay

namespace fx::tone {
// The corner of the TONE high-pass at each end of the knob, on an exponential curve (equal ratio per turn) between
// them. At TONE 0 the filter is exactly flat whatever the minimum is; it only keeps the high-pass inside at a real
// corner, so the filter leaves and returns to flat cleanly.
inline constexpr float TONE_AT_KNOB_MIN_HZ = 40.0f;
static_assert(TONE_AT_KNOB_MIN_HZ >= 20.0f && TONE_AT_KNOB_MIN_HZ <= 500.0f,
              "TONE_AT_KNOB_MIN_HZ must be between 20 and 500");
inline constexpr float TONE_AT_KNOB_MAX_HZ = 2000.0f;
static_assert(TONE_AT_KNOB_MAX_HZ >= 200.0f && TONE_AT_KNOB_MAX_HZ <= 5000.0f,
              "TONE_AT_KNOB_MAX_HZ must be between 200 and 5000");
static_assert(TONE_AT_KNOB_MIN_HZ < TONE_AT_KNOB_MAX_HZ, "TONE_AT_KNOB_MIN_HZ must be below TONE_AT_KNOB_MAX_HZ");
static_assert(TONE_AT_KNOB_MAX_HZ <
                  fx::audio::HIGHEST_CORNER_PER_SAMPLE_RATE * static_cast<float>(fx::audio::SAMPLE_RATE_HZ),
              "TONE_AT_KNOB_MAX_HZ must be below 0.45 of the sample rate");
// How long a TONE change takes to arrive, its corner and its amount alike, to within 1 %: quick enough to follow the
// hand, slow enough that a jump of the knob is a glide.
inline constexpr float TONE_SMOOTHING_MS = 50.0f;
static_assert(TONE_SMOOTHING_MS >= 5.0f && TONE_SMOOTHING_MS <= 500.0f, "TONE_SMOOTHING_MS must be between 5 and 500");
// The frames between two updates of the TONE filter's coefficients (each needs a tan, too dear for every sample);
// the smoothed corner is held between them. A divisor of the block, so every block starts with an update.
inline constexpr int TONE_COEFFICIENT_FRAMES = 16;
static_assert(TONE_COEFFICIENT_FRAMES >= 1 && TONE_COEFFICIENT_FRAMES <= 64 &&
                  fx::audio::BLOCK_FRAMES % TONE_COEFFICIENT_FRAMES == 0,
              "TONE_COEFFICIENT_FRAMES must be between 1 and 64 and a divisor of BLOCK_FRAMES");
// The resonance of the TONE high-pass (2026-12-19): the quality factor Q of the high-pass at the middle of the knob,
// where the resonance is full; the Butterworth's 0.707 at both ends of the knob. The blend with the input makes the
// peak at the corner gentler than Q: about +3.9 dB at 2.2, near 0.7 of the knob.
inline constexpr float TONE_Q_AT_RESONANCE_PEAK = 2.2f;
static_assert(TONE_Q_AT_RESONANCE_PEAK >= 0.71f && TONE_Q_AT_RESONANCE_PEAK <= 3.0f,
              "TONE_Q_AT_RESONANCE_PEAK must be between the Butterworth's 0.71 and 3");
// Not a tuning value: the most a sample peak can grow through TONE, for the bounds on sample peaks after it. A steady
// sine never gains more than the resonance's peak, but an edge can grow more: TONE's impulse response, (1 - amount)
// plus amount times the resonant high-pass's, sums in magnitude to at most about 2.95 along the knob (2.43 without the
// resonance, at the lowest corner). Measured by a test over the knob.
inline constexpr float TONE_PEAK_GAIN_BOUND = 3.2f;
static_assert(TONE_PEAK_GAIN_BOUND >= 2.43f && TONE_PEAK_GAIN_BOUND <= 3.5f,
              "TONE_PEAK_GAIN_BOUND must cover the 2.43 of the Butterworth high-pass, and at most 3.5");
}  // namespace fx::tone

namespace fx::output {
// The wet signal never goes above this, of full scale (spec section 6, "Protection").
inline constexpr float OUTPUT_CEILING = 0.9f;
static_assert(OUTPUT_CEILING >= 0.5f && OUTPUT_CEILING <= 1.0f, "OUTPUT_CEILING must be between 0.5 and 1.0");
// The output passes unchanged up to this peak, of full scale; above it the limiter turns it down to this peak.
inline constexpr float OUTPUT_LIMITER_THRESHOLD = 0.6f;
// About 31 dB per second. Slow, so the gain stays still within a wave of a low note and the sound does not pump.
inline constexpr float OUTPUT_LIMITER_RELEASE_MS = 1300.0f;
static_assert(OUTPUT_LIMITER_RELEASE_MS >= 300.0f &&
                  OUTPUT_LIMITER_RELEASE_MS <= fx::limiter::LIMITER_LONGEST_RELEASE_MS,
              "OUTPUT_LIMITER_RELEASE_MS must be between 300 and the longest release");
// The soft clip after the limiter bends only what passes above this: the start of a sudden loud sound, before the
// limiter's gain arrives. It was 0.6 while the clip was the only protection.
inline constexpr float OUTPUT_SOFT_CLIP_KNEE = 0.75f;
static_assert(OUTPUT_LIMITER_THRESHOLD >= 0.1f && OUTPUT_LIMITER_THRESHOLD < OUTPUT_SOFT_CLIP_KNEE,
              "OUTPUT_LIMITER_THRESHOLD must be between 0.1 and below OUTPUT_SOFT_CLIP_KNEE");
static_assert(OUTPUT_SOFT_CLIP_KNEE >= 0.1f && OUTPUT_SOFT_CLIP_KNEE < OUTPUT_CEILING,
              "OUTPUT_SOFT_CLIP_KNEE must be between 0.1 and below OUTPUT_CEILING");
// The soft clip's precondition: from half the ceiling up, ceiling - knee is exact in float (Sterbenz lemma), so the
// bend ends exactly at the ceiling and never above it.
static_assert(OUTPUT_SOFT_CLIP_KNEE >= OUTPUT_CEILING / 2.0f,
              "OUTPUT_SOFT_CLIP_KNEE must be at least half of OUTPUT_CEILING");
static_assert(OUTPUT_SOFT_CLIP_KNEE + (OUTPUT_CEILING - OUTPUT_SOFT_CLIP_KNEE) <= OUTPUT_CEILING,
              "the soft clip must end at or below OUTPUT_CEILING in float");
}  // namespace fx::output

namespace fx::plate {
// Decay times (T60). SPACE sets only the level: the box always uses the longest (spec section 6). The shortest is where
// SPACE started from until 2026-12-18; the plate is still tested over the whole range. Tank decay gains about 0.01 and 0.27.
inline constexpr float PLATE_DECAY_AT_SPACE_MIN_S = 0.55f;
static_assert(PLATE_DECAY_AT_SPACE_MIN_S >= 0.1f && PLATE_DECAY_AT_SPACE_MIN_S <= 20.0f,
              "PLATE_DECAY_AT_SPACE_MIN_S must be between 0.1 and 20");
inline constexpr float PLATE_DECAY_AT_SPACE_MAX_S = 1.9f;
static_assert(PLATE_DECAY_AT_SPACE_MAX_S >= 0.1f && PLATE_DECAY_AT_SPACE_MAX_S <= 20.0f,
              "PLATE_DECAY_AT_SPACE_MAX_S must be between 0.1 and 20");
static_assert(PLATE_DECAY_AT_SPACE_MAX_S >= PLATE_DECAY_AT_SPACE_MIN_S,
              "PLATE_DECAY_AT_SPACE_MAX_S must not be below PLATE_DECAY_AT_SPACE_MIN_S");
// The level of the reverb follows SPACE on an audio taper, SPACE ^ this: exactly 0 at 0 and 1 at 1, gentle in the
// lower half of the knob (2 gives -12 dB at half the knob, as LEVEL). 1 is a straight line. Chosen by ear on 2026-12-17
// (T15b) against the straight line.
inline constexpr float SPACE_LEVEL_CURVE_EXPONENT = 2.0f;
static_assert(SPACE_LEVEL_CURVE_EXPONENT >= 1.0f && SPACE_LEVEL_CURVE_EXPONENT <= 4.0f,
              "SPACE_LEVEL_CURVE_EXPONENT must be between 1 and 4");
// Not tuning values: the decay times the plate keeps any setting between (0, negative and NaN give the shortest,
// infinity the longest), so the tank's decay gain stays in [0, 1) and the plate stays stable.
inline constexpr float PLATE_SHORTEST_DECAY_S = 0.01f;
inline constexpr float PLATE_LONGEST_DECAY_S = 20.0f;
static_assert(PLATE_SHORTEST_DECAY_S > 0.0f && PLATE_SHORTEST_DECAY_S <= PLATE_DECAY_AT_SPACE_MIN_S,
              "PLATE_SHORTEST_DECAY_S must be above 0 and not above PLATE_DECAY_AT_SPACE_MIN_S");
static_assert(PLATE_LONGEST_DECAY_S >= PLATE_DECAY_AT_SPACE_MAX_S && PLATE_LONGEST_DECAY_S <= 20.0f,
              "PLATE_LONGEST_DECAY_S must be between PLATE_DECAY_AT_SPACE_MAX_S and 20");
// How long a SPACE change takes to arrive, the reverb's level and its decay alike, to within 1 % (two one-poles in a
// row, so a jump starts without a kink: the reverb can leave exact silence). Slow against a block, so SPACE moving
// every block barely moves the reverb; at least 50 ms for the click detector's calibration, as SEND.
inline constexpr float SPACE_SMOOTHING_MS = 100.0f;
static_assert(SPACE_SMOOTHING_MS >= 50.0f && SPACE_SMOOTHING_MS <= 500.0f,
              "SPACE_SMOOTHING_MS must be between 50 and 500");
// The decay gain glides every frame: stepped every 4 frames, it leaves steps in a quiet tail that the click detector
// flags. The allpass diffusion that follows it, and the scale of that allpass's taps (a division), are updated only
// every this many frames and held between: they move far less against their own size. Measured on a 220 Hz tail
// with the decay stepping between the ends of SPACE, the worst click ratio is 0.44 at 4 frames (0.26 at every frame,
// 0.94 at 8, 2.3 at 16; the detector's limit is 3). A divisor of the block, so every block starts with an update.
inline constexpr int PLATE_DIFFUSION_UPDATE_FRAMES = 4;
static_assert(PLATE_DIFFUSION_UPDATE_FRAMES >= 1 && PLATE_DIFFUSION_UPDATE_FRAMES <= 64 &&
                  fx::audio::BLOCK_FRAMES % PLATE_DIFFUSION_UPDATE_FRAMES == 0,
              "PLATE_DIFFUSION_UPDATE_FRAMES must be between 1 and 64 and a divisor of BLOCK_FRAMES");

// ---- The plate (T15a): Dattorro's plate (Dattorro, "Effect Design Part 1: Reverberator and Other Filters", JAES
// 45(9), 1997, figure 1 and table 2). Every length is the paper's at 29761 Hz times 44100 / 29761 (1.4818), rounded.
// Not in the paper: a one-pole high-pass on the input keeps DC and the lowest rumble out of the tank. The tank passes
// DC at gain 1 / (1 - g) on each branch (g the decay gain) and the paper's taps do not cancel it: at DC the first
// delays hold x / (1 - g), the allpasses' nodes g x / ((1 - g) (1 - d)) (d the decay diffusion 2) and the second delays
// g x / (1 - g), and the taps sum two first-delay taps more than they take away, take away four allpass taps and
// cancel the second delays. So without it the plate's gain at DC would be PLATE_OUTPUT_GAIN (2 - 4 g / (1 - d)) /
// (1 - g): 43 times PLATE_OUTPUT_GAIN at the longest decay.
// An octave below a low voice, so it takes 1 dB off 80 Hz.
inline constexpr float PLATE_INPUT_HIGHPASS_HZ = 40.0f;
static_assert(PLATE_INPUT_HIGHPASS_HZ >= 10.0f && PLATE_INPUT_HIGHPASS_HZ <= 200.0f,
              "PLATE_INPUT_HIGHPASS_HZ must be between 10 and 200");
// Then a one-pole low-pass, y = b x + (1 - b) y[-1], b the paper's bandwidth (0.9995: a gentle darkening).
inline constexpr float PLATE_BANDWIDTH = 0.9995f;
static_assert(PLATE_BANDWIDTH > 0.0f && PLATE_BANDWIDTH <= 1.0f, "PLATE_BANDWIDTH must be above 0 and at most 1");
// Then four allpass diffusers in series (paper 142, 107, 379, 277), with the paper's input diffusion 1 on the first
// two and input diffusion 2 on the last two.
inline constexpr std::array<size_t, 4> PLATE_INPUT_DIFFUSER_FRAMES = {210, 159, 562, 410};
static_assert([] {
    for (size_t frames : PLATE_INPUT_DIFFUSER_FRAMES) {
        if (frames < 50 || frames > 2000) return false;
    }
    return true;
}(), "each of PLATE_INPUT_DIFFUSER_FRAMES must be between 50 and 2000");
inline constexpr std::array<float, 4> PLATE_INPUT_DIFFUSER_GAINS = {0.75f, 0.75f, 0.625f, 0.625f};
static_assert([] {
    for (float gain : PLATE_INPUT_DIFFUSER_GAINS) {
        if (gain < 0.0f || gain > 0.9f) return false;
    }
    return true;
}(), "each of PLATE_INPUT_DIFFUSER_GAINS must be between 0 and 0.9");

// The tank: two branches that feed each other, index 0 the left one, 1 the right. Each is a modulated allpass
// (paper 672 and 908), a delay (4453, 4217), the damping, the decay gain, an allpass (1800, 2656) and a delay (3720,
// 3163). The end of each branch is added to the diffused input of the other.
inline constexpr size_t PLATE_BRANCHES = 2;
inline constexpr std::array<size_t, PLATE_BRANCHES> PLATE_MODULATED_ALLPASS_FRAMES = {996, 1345};
inline constexpr std::array<size_t, PLATE_BRANCHES> PLATE_FIRST_DELAY_FRAMES = {6598, 6249};
inline constexpr std::array<size_t, PLATE_BRANCHES> PLATE_TANK_ALLPASS_FRAMES = {2667, 3936};
inline constexpr std::array<size_t, PLATE_BRANCHES> PLATE_SECOND_DELAY_FRAMES = {5512, 4687};
static_assert([] {
    for (size_t branch = 0; branch < PLATE_BRANCHES; ++branch) {
        if (PLATE_MODULATED_ALLPASS_FRAMES[branch] < 100 || PLATE_MODULATED_ALLPASS_FRAMES[branch] > 3000) return false;
        if (PLATE_FIRST_DELAY_FRAMES[branch] < 1000 || PLATE_FIRST_DELAY_FRAMES[branch] > 12000) return false;
        if (PLATE_TANK_ALLPASS_FRAMES[branch] < 100 || PLATE_TANK_ALLPASS_FRAMES[branch] > 6000) return false;
        if (PLATE_SECOND_DELAY_FRAMES[branch] < 1000 || PLATE_SECOND_DELAY_FRAMES[branch] > 12000) return false;
    }
    return true;
}(), "the tank lengths must be 100..3000 (modulated allpasses), 1000..12000 (delays) and 100..6000 (allpasses)");
// The share of the previous damped value each branch keeps, y = (1 - d) x + d y[-1] (the paper's damping, there
// 0.0005): more damping, darker and shorter highs. DC passes at gain 1, so the decay gain alone sets the decay of the
// lows.
inline constexpr float PLATE_DAMPING = 0.3f;
static_assert(PLATE_DAMPING >= 0.0f && PLATE_DAMPING <= 0.9f, "PLATE_DAMPING must be between 0 and 0.9");
// The paper's decay diffusion 1 (the modulated allpasses, with the paper's inverted sign) and decay diffusion 2 (the
// second allpasses). Decay diffusion 2 follows the decay gain as the paper sets it: the gain plus 0.15, between 0.25
// and 0.5, so at short decays the allpass does not ring on longer than the tank (0.5 on the right branch's 3936 frames
// is a T60 of 0.89 s of its own).
inline constexpr float PLATE_DECAY_DIFFUSION_1 = 0.7f;
static_assert(PLATE_DECAY_DIFFUSION_1 >= 0.0f && PLATE_DECAY_DIFFUSION_1 <= 0.9f,
              "PLATE_DECAY_DIFFUSION_1 must be between 0 and 0.9");
inline constexpr float PLATE_DECAY_DIFFUSION_2_ABOVE_DECAY = 0.15f;
inline constexpr float PLATE_DECAY_DIFFUSION_2_MIN = 0.25f;
inline constexpr float PLATE_DECAY_DIFFUSION_2_MAX = 0.5f;
static_assert(PLATE_DECAY_DIFFUSION_2_ABOVE_DECAY >= 0.0f && PLATE_DECAY_DIFFUSION_2_ABOVE_DECAY <= 0.5f,
              "PLATE_DECAY_DIFFUSION_2_ABOVE_DECAY must be between 0 and 0.5");
static_assert(PLATE_DECAY_DIFFUSION_2_MIN >= 0.0f && PLATE_DECAY_DIFFUSION_2_MIN <= PLATE_DECAY_DIFFUSION_2_MAX &&
                  PLATE_DECAY_DIFFUSION_2_MAX <= 0.9f,
              "PLATE_DECAY_DIFFUSION_2_MIN and _MAX must be between 0 and 0.9, the minimum not above the maximum");
// How far each modulated allpass's delay swings either way (paper 16 at 29761 Hz) and how fast, each branch at its own
// rate so the two never move together (paper: about 1 Hz). The excursion sizes the extra memory of the two allpasses.
inline constexpr size_t PLATE_MODULATION_EXCURSION_FRAMES = 24;
static_assert(PLATE_MODULATION_EXCURSION_FRAMES <= 32, "PLATE_MODULATION_EXCURSION_FRAMES must be at most 32");
inline constexpr std::array<float, PLATE_BRANCHES> PLATE_MODULATION_RATES_HZ = {0.8f, 1.1f};
static_assert([] {
    for (float hz : PLATE_MODULATION_RATES_HZ) {
        if (hz < 0.2f || hz > 3.0f) return false;
    }
    return PLATE_MODULATION_RATES_HZ[0] != PLATE_MODULATION_RATES_HZ[1];
}(), "each of PLATE_MODULATION_RATES_HZ must be between 0.2 and 3, and the two must differ");

// The output: the sum of the paper's left and right outputs (table 2), each tap a line of a branch read some frames
// after its input, added or taken away. Mono: the two outputs are summed, so the plate keeps all fourteen taps. The tap
// table is tuning, so it lives here with its types; PlateReverb reads it. An allpass tap reads the paper's node.
enum class PlateTapLine { FirstDelay, Allpass, SecondDelay };
struct PlateTap {
    size_t branch;
    PlateTapLine line;
    size_t frames;
    float sign;
};
inline constexpr std::array<PlateTap, 14> PLATE_OUTPUT_TAPS = {{
    // The paper's left output: 266, 2974 (right first delay), 1913 (right allpass), 1996 (right second delay), 1990
    // (left first delay), 187 (left allpass), 1066 (left second delay).
    {1, PlateTapLine::FirstDelay, 394, 1.0f},
    {1, PlateTapLine::FirstDelay, 4407, 1.0f},
    {1, PlateTapLine::Allpass, 2835, -1.0f},
    {1, PlateTapLine::SecondDelay, 2958, 1.0f},
    {0, PlateTapLine::FirstDelay, 2949, -1.0f},
    {0, PlateTapLine::Allpass, 277, -1.0f},
    {0, PlateTapLine::SecondDelay, 1580, -1.0f},
    // The paper's right output: 353, 3627 (left first delay), 1228 (left allpass), 2673 (left second delay), 2111
    // (right first delay), 335 (right allpass), 121 (right second delay).
    {0, PlateTapLine::FirstDelay, 523, 1.0f},
    {0, PlateTapLine::FirstDelay, 5375, 1.0f},
    {0, PlateTapLine::Allpass, 1820, -1.0f},
    {0, PlateTapLine::SecondDelay, 3961, 1.0f},
    {1, PlateTapLine::FirstDelay, 3128, -1.0f},
    {1, PlateTapLine::Allpass, 496, -1.0f},
    {1, PlateTapLine::SecondDelay, 179, -1.0f},
}};
// Every tap reads inside its line, after the line's input (a tap at 0 would be a direct part), and adds or takes away.
static_assert([] {
    for (const PlateTap& tap : PLATE_OUTPUT_TAPS) {
        if (tap.branch >= PLATE_BRANCHES || tap.frames == 0 || (tap.sign != 1.0f && tap.sign != -1.0f)) return false;
        const size_t lineFrames = tap.line == PlateTapLine::FirstDelay  ? PLATE_FIRST_DELAY_FRAMES[tap.branch]
                                  : tap.line == PlateTapLine::Allpass   ? PLATE_TANK_ALLPASS_FRAMES[tap.branch]
                                                                        : PLATE_SECOND_DELAY_FRAMES[tap.branch];
        if (tap.frames > lineFrames) return false;
    }
    return true;
}(), "each of PLATE_OUTPUT_TAPS must read inside its line, after its input, with a sign of +1 or -1");
// Not in the paper: the high-cut, a one-pole low-pass (6 dB per octave) on the summed taps, so the "s" and "th" of a
// voice (4 to 9 kHz) ring a little softer in the reverb than in the plate alone. Chosen by ear on 2026-12-17 (T15b):
// 6 kHz on the output, against 8 and 4.5 kHz and against the same high-cut on the plate's input, which was not chosen.
// At PLATE_HIGH_CUT_OFF_HZ it is off: the plate is then the T15a plate bit for bit.
inline constexpr float PLATE_HIGH_CUT_OFF_HZ = 20000.0f;
inline constexpr float PLATE_HIGH_CUT_HZ = 6000.0f;
// Narrower than T15b's brief (2000 to 20000 Hz): when on, below a quarter of the sample rate (11025 Hz), where the
// one-pole's state update stays a mix of state and input with weights 0..1, so a tail through it ends in exact zeros
// as the test bound (onePoleFramesToExactZero) assumes. At or above that only the off value is allowed.
inline constexpr float PLATE_HIGH_CUT_ON_BELOW_HZ = static_cast<float>(fx::audio::SAMPLE_RATE_HZ) / 4.0f;
static_assert((PLATE_HIGH_CUT_HZ >= 2000.0f && PLATE_HIGH_CUT_HZ < PLATE_HIGH_CUT_ON_BELOW_HZ) ||
                  PLATE_HIGH_CUT_HZ == PLATE_HIGH_CUT_OFF_HZ,
              "PLATE_HIGH_CUT_HZ must be from 2000 Hz to below SAMPLE_RATE_HZ / 4, or PLATE_HIGH_CUT_OFF_HZ (off)");
// The gain of the summed taps, so the plate's level is moderate (paper: 0.6 on each output). Chosen by ear on
// 2026-12-17 (T15b) against 0.16 and 0.22. As shipped (high-cut at 6 kHz) a 220 Hz vowel peaking at -3 dBFS peaks at
// 0.56 at SPACE 1 (0.50 and 0.68 with the others), and white noise comes out about 12 dB below the input. With the
// high-cut off, steady noise at the top of SPACE comes out about 8 dB below the input (-7.8 dB), so a vowel peaking at
// -3 dBFS (the CLIP threshold) mostly peaks under the output clip's knee (0.6; median 0.58 over 98..784 Hz) and a
// melodica note near it (median 0.63); the high-cut takes little from either. A reverb's gain for single frequencies
// swings by about 8 dB around that.
inline constexpr float PLATE_OUTPUT_GAIN = 0.18f;
static_assert(PLATE_OUTPUT_GAIN > 0.0f && PLATE_OUTPUT_GAIN <= 1.0f, "PLATE_OUTPUT_GAIN must be above 0 and at most 1");
// How many blocks the reverb is behind the repeats: the plate runs on the other CPU core, which gets a block when the
// audio core has finished it and has until the block after the next to give it back, 2.9 ms in all. 1 would make the
// audio core wait; more would only add slack. The host computes the same latency.
inline constexpr int REVERB_LATENCY_BLOCKS = 2;
static_assert(REVERB_LATENCY_BLOCKS == 2 || REVERB_LATENCY_BLOCKS == 4,
              "REVERB_LATENCY_BLOCKS must be 2 or 4: at least 2, and a power of two for the wrapping block counts");
inline constexpr int REVERB_LATENCY_FRAMES = REVERB_LATENCY_BLOCKS * fx::audio::BLOCK_FRAMES;
}  // namespace fx::plate

namespace fx::controls {
// How often the control core reads the panel. One ADS7830 read is about 100 us at 400 kHz, so 8 single reads take
// about 0.8 ms of bus time; each channel is read once per scan.
inline constexpr float CONTROL_SCAN_MS = 10.0f;
static_assert(CONTROL_SCAN_MS >= 1.0f && CONTROL_SCAN_MS <= 50.0f, "CONTROL_SCAN_MS must be between 1 and 50");

// A fast turn of a knob arrives within this (to within 1 %). 160 ms from a model of a noisy 10 s turn: the worst
// output step is 1.40 codes per scan at 80 ms, 1.07 at 120, 0.87 at 160 and 0.74 at 200.
inline constexpr float KNOB_SMOOTHING_MS = 160.0f;
static_assert(KNOB_SMOOTHING_MS >= 2.0f * CONTROL_SCAN_MS && KNOB_SMOOTHING_MS <= 400.0f,
              "KNOB_SMOOTHING_MS must be between 2 scans and 400");

// The follower's dead band in codes, also the dead zone at each end of the knob, so the ends read exactly 0 and 1.
inline constexpr int KNOB_HYSTERESIS_LSB = 1;
static_assert(KNOB_HYSTERESIS_LSB >= 1 && KNOB_HYSTERESIS_LSB <= 4, "KNOB_HYSTERESIS_LSB must be between 1 and 4");

// The SONG/CHAOS switch is read as a voltage: one position near 0 V, the other near full scale.
inline constexpr int SWITCH_HIGH_ABOVE_CODE = 170;
inline constexpr int SWITCH_LOW_BELOW_CODE = 85;
static_assert(SWITCH_LOW_BELOW_CODE >= 16 && SWITCH_LOW_BELOW_CODE < SWITCH_HIGH_ABOVE_CODE &&
                  SWITCH_HIGH_ABOVE_CODE <= 239,
              "the switch thresholds must be between 16 and 239, the low one below the high one");
// Which polarity of the switch is CHAOS.
inline constexpr bool MODE_CHAOS_AT_HIGH_CODE = true;

// The expression pedal's codes at the two ends of its travel. Measured on the box 2026-12-22: 75 at the heel, 196 at
// the toe, 255 with nothing plugged in (docs/analog/README.md). Both ends are set a few codes inside the travel, so the
// pedal reaches exactly 0 and 1. An empty jack is above the toe, so it reads as PEDAL_UNPLUGGED with no detection.
inline constexpr int PEDAL_HEEL_CODE = 78;
inline constexpr int PEDAL_TOE_CODE = 192;
static_assert(PEDAL_HEEL_CODE >= 0 && PEDAL_TOE_CODE <= 255 && PEDAL_TOE_CODE - PEDAL_HEEL_CODE >= 32,
              "the pedal ends must be ADC codes, the toe at least 32 above the heel");

// The ADS7830 channels, as wired.
// The ADS7830 has 8 single-ended channels.
inline constexpr size_t ADC_CHANNELS = 8;
static_assert(ADC_CHANNELS == 8, "the ADS7830 has 8 channels");
inline constexpr std::array<size_t, 6> KNOB_CHANNELS = {0, 1, 2, 3, 4, 5};  // SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE
inline constexpr size_t PEDAL_CHANNEL = 7;
inline constexpr size_t MODE_CHANNEL = 6;
static_assert([] {
    std::array<bool, ADC_CHANNELS> used{};
    for (size_t channel : KNOB_CHANNELS) {
        if (channel >= ADC_CHANNELS || used[channel]) return false;
        used[channel] = true;
    }
    if (PEDAL_CHANNEL >= ADC_CHANNELS || used[PEDAL_CHANNEL]) return false;
    used[PEDAL_CHANNEL] = true;
    return MODE_CHANNEL < ADC_CHANNELS && !used[MODE_CHANNEL];
}(), "the knob, pedal and switch channels must be distinct and below ADC_CHANNELS");
}  // namespace fx::controls

// After fx::controls: the indicator is read by a control scan, so the scan must outlast an audio block.
namespace fx::clip {
// The CLIP LED shows that the codec input is close to clipping. A codec sample of N bits is divided by 2^(N-1), so
// full scale is 1.0; the threshold means "close to the ADC clipping" with the codec's ADC digital volume at 0 dB and
// its ALC off.
inline constexpr float CLIP_THRESHOLD_DBFS = -3.0f;
static_assert(CLIP_THRESHOLD_DBFS >= -12.0f && CLIP_THRESHOLD_DBFS <= 0.0f,
              "CLIP_THRESHOLD_DBFS must be between -12 and 0");
// 10^(CLIP_THRESHOLD_DBFS / 20) of full scale; std::pow is not constexpr, so the literal is tied to the dBFS value
// by testTheThresholdIsMinus3DbfsInLinearFullScale (test_effects).
inline constexpr float CLIP_THRESHOLD = 0.70794578f;
static_assert(CLIP_THRESHOLD > 0.0f && CLIP_THRESHOLD < 1.0f, "CLIP_THRESHOLD must be between 0 and 1 of full scale");

// The indicator stays on this long after the last sample above the threshold, so short peaks are visible.
inline constexpr float CLIP_HOLD_MS = 150.0f;
static_assert(CLIP_HOLD_MS >= 50.0f && CLIP_HOLD_MS <= 1000.0f, "CLIP_HOLD_MS must be between 50 and 1000");
inline constexpr uint32_t CLIP_HOLD_FRAMES = [] {
    const float frames = CLIP_HOLD_MS * static_cast<float>(fx::audio::SAMPLE_RATE_HZ) / 1000.0f;
    const auto whole = static_cast<uint32_t>(frames);
    return static_cast<float>(whole) < frames ? whole + 1 : whole;
}();

// Every control scan must be longer than an audio block, or some scans would find no report during the hold and the
// LED would flicker; the factor 2 covers jitter in block timing.
static_assert(fx::controls::CONTROL_SCAN_MS >=
                  2.0f * 1000.0f * static_cast<float>(fx::audio::BLOCK_FRAMES) /
                      static_cast<float>(fx::audio::SAMPLE_RATE_HZ),
              "CONTROL_SCAN_MS must be at least two audio blocks");
}  // namespace fx::clip
