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
// (below about 1.2e-38): a value at the floor times the smallest coefficient in the core (about 6e-10, the longest
// plate comb's feedback at PLATE_SHORTEST_DECAY_S) is still a normal float. 1e-6 is about -120 dBFS.
inline constexpr float EXACT_ZERO_BELOW = 1e-15f;
static_assert(EXACT_ZERO_BELOW >= 1e-20f && EXACT_ZERO_BELOW <= 1e-6f,
              "EXACT_ZERO_BELOW must be between 1e-20 and 1e-6");
// Not a tuning value: the highest corner a filter takes, as a share of the sample rate, so tan(pi fc / fs)
// stays finite and well away from its pole at fs / 2.
inline constexpr float HIGHEST_CORNER_PER_SAMPLE_RATE = 0.45f;
static_assert(HIGHEST_CORNER_PER_SAMPLE_RATE > 0.0f && HIGHEST_CORNER_PER_SAMPLE_RATE < 0.5f,
              "HIGHEST_CORNER_PER_SAMPLE_RATE must be above 0 and below 0.5 (tan has its pole at fs / 2)");
}  // namespace fx::audio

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
// LEVEL. Each is the time to reach the target within 1 % (a one-pole with tau = T / ln(100), about T / 4.6).
inline constexpr float TIME_GLIDE_MS = 300.0f;
static_assert(TIME_GLIDE_MS >= 20.0f && TIME_GLIDE_MS <= 2000.0f, "TIME_GLIDE_MS must be between 20 and 2000");
// 50 ms (tau about 10.9 ms) and not shorter: the test click detector is calibrated for gain changes with a time
// constant of 10 ms or more, and a correct one-pole send smoothing of 10 ms (tau 2.2 ms) would read as a click there.
inline constexpr float SEND_SMOOTHING_MS = 50.0f;
// The lower bound of 50 ms for both smoothing times follows from the same click detector calibration.
static_assert(SEND_SMOOTHING_MS >= 50.0f && SEND_SMOOTHING_MS <= 100.0f,
              "SEND_SMOOTHING_MS must be between 50 and 100");
inline constexpr float FEEDBACK_SMOOTHING_MS = 50.0f;
static_assert(FEEDBACK_SMOOTHING_MS >= 50.0f && FEEDBACK_SMOOTHING_MS <= 500.0f,
              "FEEDBACK_SMOOTHING_MS must be between 50 and 500");
// The smoothing of LEVEL, on the repeats after the loop; at least 50 ms for the same reason as SEND.
inline constexpr float LEVEL_SMOOTHING_MS = 50.0f;
static_assert(LEVEL_SMOOTHING_MS >= 50.0f && LEVEL_SMOOTHING_MS <= 500.0f,
              "LEVEL_SMOOTHING_MS must be between 50 and 500");

// The low-pass and the high-pass inside the feedback loop; they only cut.
inline constexpr float DELAY_LOOP_LOWPASS_HZ = 6000.0f;
static_assert(DELAY_LOOP_LOWPASS_HZ >= 1000.0f && DELAY_LOOP_LOWPASS_HZ <= 18000.0f,
              "DELAY_LOOP_LOWPASS_HZ must be between 1000 and 18000");
// Listening candidates for the tape character (T9c), not device tuning: darker loop low-pass corners Jakub compares
// by ear against DELAY_LOOP_LOWPASS_HZ. The closing round keeps the picked one as DELAY_LOOP_LOWPASS_HZ.
inline constexpr float DELAY_LOOP_LOWPASS_CANDIDATE_DARK_HZ = 4500.0f;
static_assert(DELAY_LOOP_LOWPASS_CANDIDATE_DARK_HZ >= 1000.0f &&
                  DELAY_LOOP_LOWPASS_CANDIDATE_DARK_HZ < DELAY_LOOP_LOWPASS_HZ,
              "DELAY_LOOP_LOWPASS_CANDIDATE_DARK_HZ must be at least 1000 and below DELAY_LOOP_LOWPASS_HZ");
inline constexpr float DELAY_LOOP_LOWPASS_CANDIDATE_DARKER_HZ = 3500.0f;
static_assert(DELAY_LOOP_LOWPASS_CANDIDATE_DARKER_HZ >= 1000.0f &&
                  DELAY_LOOP_LOWPASS_CANDIDATE_DARKER_HZ < DELAY_LOOP_LOWPASS_CANDIDATE_DARK_HZ,
              "DELAY_LOOP_LOWPASS_CANDIDATE_DARKER_HZ must be at least 1000 and below the dark candidate");
inline constexpr float DELAY_LOOP_HIGHPASS_HZ = 100.0f;
static_assert(DELAY_LOOP_HIGHPASS_HZ >= 20.0f && DELAY_LOOP_HIGHPASS_HZ <= 500.0f,
              "DELAY_LOOP_HIGHPASS_HZ must be between 20 and 500");
// The soft clip on the feedback inside the loop: it bounds a self-oscillating loop (CHAOS) below the ceiling, and a
// loud voice near full SONG feedback bends gently above the knee, tape-like.
inline constexpr float DELAY_LOOP_CLIP_CEILING = 0.9f;
static_assert(DELAY_LOOP_CLIP_CEILING > 0.0f && DELAY_LOOP_CLIP_CEILING <= 1.0f,
              "DELAY_LOOP_CLIP_CEILING must be above 0 and at most 1");
inline constexpr float DELAY_LOOP_CLIP_KNEE = 0.5f;
// The soft clip's precondition: from half the ceiling up, ceiling - knee is exact in float (Sterbenz lemma), so the
// bend ends exactly at the ceiling and never above it.
static_assert(DELAY_LOOP_CLIP_KNEE >= DELAY_LOOP_CLIP_CEILING / 2.0f && DELAY_LOOP_CLIP_KNEE < DELAY_LOOP_CLIP_CEILING,
              "DELAY_LOOP_CLIP_KNEE must be at least half of DELAY_LOOP_CLIP_CEILING and below it");
static_assert(DELAY_LOOP_CLIP_KNEE + (DELAY_LOOP_CLIP_CEILING - DELAY_LOOP_CLIP_KNEE) <= DELAY_LOOP_CLIP_CEILING,
              "the loop soft clip must end at or below DELAY_LOOP_CLIP_CEILING in float");
// The gain of the delay repeats with LEVEL at its maximum. At most 1: LEVEL never boosts.
inline constexpr float DELAY_LEVEL_MAX = 1.0f;
static_assert(DELAY_LEVEL_MAX >= 0.1f && DELAY_LEVEL_MAX <= 1.0f, "DELAY_LEVEL_MAX must be between 0.1 and 1");
// The LEVEL knob is an audio taper: DELAY_LEVEL_MAX * LEVEL ^ this. 1 is a straight line; 2 gives about -12 dB at half
// the knob.
inline constexpr float LEVEL_CURVE_EXPONENT = 2.0f;
static_assert(LEVEL_CURVE_EXPONENT >= 1.0f && LEVEL_CURVE_EXPONENT <= 4.0f,
              "LEVEL_CURVE_EXPONENT must be between 1 and 4");

// ---- The tape character (T9c): wow, flutter, hiss and the loop saturation. Candidates until Jakub picks one sound.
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

// Hiss: quiet white noise under the repeats, gated by them, so it is there only while there are repeats.
// The linear peak of the hiss, about -66 dB.
inline constexpr float HISS_LEVEL = 0.0005f;
// The loudest hiss a character may have (about -50 dB), for listening; a louder setting is kept at this.
inline constexpr float HISS_LEVEL_MAX = 0.003f;
static_assert(HISS_LEVEL_MAX > 0.0f && HISS_LEVEL_MAX <= 0.01f, "HISS_LEVEL_MAX must be above 0 and at most 0.01");
// A hiss level below this is kept at 0: far below hearing, and it keeps the hiss (level times the gate's gain, at least
// 1e-14 while it is open, times the noise, at least 2^-23 in magnitude unless 0) a normal float, never a denormal.
inline constexpr float HISS_LEVEL_FLOOR = 1e-6f;
static_assert(HISS_LEVEL_FLOOR > 0.0f && HISS_LEVEL_FLOOR <= 1e-5f,
              "HISS_LEVEL_FLOOR must be above 0 and at most 1e-5");
static_assert(HISS_LEVEL >= 0.0f && HISS_LEVEL <= HISS_LEVEL_MAX, "HISS_LEVEL must be between 0 and HISS_LEVEL_MAX");
static_assert(HISS_LEVEL == 0.0f || HISS_LEVEL >= HISS_LEVEL_FLOOR,
              "HISS_LEVEL must be 0 or at least HISS_LEVEL_FLOOR");
// Repeats at this peak (linear, -20 dB) get the full hiss; below it the hiss falls with them.
inline constexpr float HISS_GATE_FULL_ENVELOPE = 0.1f;
static_assert(HISS_GATE_FULL_ENVELOPE >= 0.01f && HISS_GATE_FULL_ENVELOPE <= 0.5f,
              "HISS_GATE_FULL_ENVELOPE must be between 0.01 and 0.5");
// The release of the gate's envelope, to within 1 %, as every smoothing time.
inline constexpr float HISS_GATE_RELEASE_MS = 50.0f;
static_assert(HISS_GATE_RELEASE_MS >= 10.0f && HISS_GATE_RELEASE_MS <= 500.0f,
              "HISS_GATE_RELEASE_MS must be between 10 and 500");
inline constexpr uint32_t HISS_SEED = 0x9E3779B9u;
static_assert(HISS_SEED != 0u && HISS_SEED != TAPE_WOBBLE_SEED,
              "HISS_SEED must not be 0 and must differ from TAPE_WOBBLE_SEED");
// The gated hiss adds at most HISS_LEVEL / HISS_GATE_FULL_ENVELOPE of the repeats to the loop: with the loudest hiss
// in the loop, a SONG tail must still die out.
static_assert(SONG_FEEDBACK_MAX * (1.0f + HISS_LEVEL_MAX / HISS_GATE_FULL_ENVELOPE) < 1.0f,
              "SONG_FEEDBACK_MAX with the loudest hiss in the loop must stay below a loop gain of 1");

// Where the hiss joins the repeats: at the read head (on the way out only) or in the loop (fed back like tape copies
// of tape). Declared here, not in the effects, so this file includes no effects header.
enum class HissPlacement { ReadHead, Loop };
// The curve of the loop clip, the tape's saturation: each odd, 0 at 0, slope at most 1 and never above the ceiling.
enum class LoopSaturation { Knee, Cubic, RationalTanh };
inline constexpr HissPlacement HISS_PLACEMENT = HissPlacement::ReadHead;
static_assert(HISS_PLACEMENT == HissPlacement::ReadHead || HISS_PLACEMENT == HissPlacement::Loop,
              "HISS_PLACEMENT must be one of the named placements");
inline constexpr LoopSaturation LOOP_SATURATION = LoopSaturation::Knee;
static_assert(LOOP_SATURATION == LoopSaturation::Knee || LOOP_SATURATION == LoopSaturation::Cubic ||
                  LOOP_SATURATION == LoopSaturation::RationalTanh,
              "LOOP_SATURATION must be one of the named curves");
}  // namespace fx::delay

namespace fx::tone {
// The corner of the TONE high-pass at each end of the knob, on an exponential curve (equal ratio per turn) between
// them. At TONE 0 the filter is exactly flat whatever the minimum is; it only keeps the low-pass inside at a real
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
}  // namespace fx::tone

namespace fx::output {
// The wet signal never goes above this, of full scale (spec section 6, "Protection").
inline constexpr float OUTPUT_CEILING = 0.9f;
static_assert(OUTPUT_CEILING >= 0.5f && OUTPUT_CEILING <= 1.0f, "OUTPUT_CEILING must be between 0.5 and 1.0");
// Below this level, of full scale, the output passes unchanged; above it the soft clip bends towards the ceiling.
inline constexpr float OUTPUT_SOFT_CLIP_KNEE = 0.6f;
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
// The rough plate, a stand-in until the final plate is chosen by ear. The first four comb and first two allpass
// lengths of Freeverb at 44.1 kHz (Jezar at Dreampoint, public domain).
inline constexpr std::array<size_t, 4> PLATE_COMB_FRAMES = {1116, 1188, 1277, 1356};
static_assert([] {
    for (size_t frames : PLATE_COMB_FRAMES) {
        if (frames < 100 || frames > 10000) return false;
    }
    return true;
}(), "each of PLATE_COMB_FRAMES must be between 100 and 10000");
inline constexpr std::array<size_t, 2> PLATE_ALLPASS_FRAMES = {556, 441};
static_assert([] {
    for (size_t frames : PLATE_ALLPASS_FRAMES) {
        if (frames < 50 || frames > 5000) return false;
    }
    return true;
}(), "each of PLATE_ALLPASS_FRAMES must be between 50 and 5000");
inline constexpr float PLATE_ALLPASS_GAIN = 0.5f;
static_assert(PLATE_ALLPASS_GAIN >= 0.0f && PLATE_ALLPASS_GAIN <= 0.9f, "PLATE_ALLPASS_GAIN must be between 0 and 0.9");
// The share of the previous damped value each comb keeps: more damping, darker and shorter highs.
inline constexpr float PLATE_DAMPING = 0.2f;
static_assert(PLATE_DAMPING >= 0.0f && PLATE_DAMPING <= 0.9f, "PLATE_DAMPING must be between 0 and 0.9");
// The decay time (T60) at each end of SPACE, on a straight line between them; comb feedbacks of about 0.7 and 0.9.
inline constexpr float PLATE_DECAY_AT_SPACE_MIN_S = 0.55f;
static_assert(PLATE_DECAY_AT_SPACE_MIN_S >= 0.1f && PLATE_DECAY_AT_SPACE_MIN_S <= 20.0f,
              "PLATE_DECAY_AT_SPACE_MIN_S must be between 0.1 and 20");
inline constexpr float PLATE_DECAY_AT_SPACE_MAX_S = 1.9f;
static_assert(PLATE_DECAY_AT_SPACE_MAX_S >= 0.1f && PLATE_DECAY_AT_SPACE_MAX_S <= 20.0f,
              "PLATE_DECAY_AT_SPACE_MAX_S must be between 0.1 and 20");
static_assert(PLATE_DECAY_AT_SPACE_MAX_S >= PLATE_DECAY_AT_SPACE_MIN_S,
              "PLATE_DECAY_AT_SPACE_MAX_S must not be below PLATE_DECAY_AT_SPACE_MIN_S");
// Not tuning values: the decay times the plate keeps any setting between (0, negative and NaN give the shortest,
// infinity the longest), so every comb feedback stays in [0, 1) and the plate stays stable.
inline constexpr float PLATE_SHORTEST_DECAY_S = 0.01f;
inline constexpr float PLATE_LONGEST_DECAY_S = 20.0f;
static_assert(PLATE_SHORTEST_DECAY_S > 0.0f && PLATE_SHORTEST_DECAY_S <= PLATE_DECAY_AT_SPACE_MIN_S,
              "PLATE_SHORTEST_DECAY_S must be above 0 and not above PLATE_DECAY_AT_SPACE_MIN_S");
static_assert(PLATE_LONGEST_DECAY_S >= PLATE_DECAY_AT_SPACE_MAX_S && PLATE_LONGEST_DECAY_S <= 20.0f,
              "PLATE_LONGEST_DECAY_S must be between PLATE_DECAY_AT_SPACE_MAX_S and 20");
}  // namespace fx::plate
