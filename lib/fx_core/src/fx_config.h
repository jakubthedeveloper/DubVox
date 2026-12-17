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

// The low-pass and the high-pass inside the feedback loop; they only cut. The low-pass is the tape's loss of highs:
// 4500 Hz chosen by ear on 2026-12-15 (T9c; 3500 was too dark, T9b had 6000), to be checked with a real voice for
// repeats that die too fast.
inline constexpr float DELAY_LOOP_LOWPASS_HZ = 4500.0f;
static_assert(DELAY_LOOP_LOWPASS_HZ >= 1000.0f && DELAY_LOOP_LOWPASS_HZ <= 18000.0f,
              "DELAY_LOOP_LOWPASS_HZ must be between 1000 and 18000");
inline constexpr float DELAY_LOOP_HIGHPASS_HZ = 100.0f;
static_assert(DELAY_LOOP_HIGHPASS_HZ >= 20.0f && DELAY_LOOP_HIGHPASS_HZ <= 500.0f,
              "DELAY_LOOP_HIGHPASS_HZ must be between 20 and 500");
// The clip on the feedback inside the loop (the tape's saturation, LOOP_SATURATION): it bounds a self-oscillating
// loop (CHAOS) below the ceiling, whichever its curve.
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
// DELAY_LOOP_CLIP_CEILING. Cubic is the device's (chosen by ear on 2026-12-15, T9c): a soft third harmonic on every
// repeat. Knee is the T9a loop clip (DELAY_LOOP_CLIP_KNEE), kept only for TapeCharacter::none(), so the delay without
// a tape character stays the T9b delay bit for bit. Declared here, not in the effects, so this file includes no
// effects header.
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
// Not a tuning value: the most a sample peak can grow through TONE, for the bounds on sample peaks after it. A steady
// sine never gains, but an edge can: TONE's impulse response, (1 - amount) plus amount times the two-pole Butterworth
// high-pass's, sums in magnitude to at most 2.43 (the high-pass's at the lowest corner; less at higher corners).
inline constexpr float TONE_PEAK_GAIN_BOUND = 2.5f;
static_assert(TONE_PEAK_GAIN_BOUND >= 2.43f && TONE_PEAK_GAIN_BOUND <= 3.0f,
              "TONE_PEAK_GAIN_BOUND must cover the 2.43 of the two-pole Butterworth high-pass, and at most 3");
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

namespace fx::controls {
// How often the control core reads the panel. One ADS7830 read is about 100 us at 400 kHz, so 8 single reads take
// about 0.8 ms of bus time; stage 3 reads each channel once or twice per scan, not 8 times (6.4 ms).
inline constexpr float CONTROL_SCAN_MS = 10.0f;
static_assert(CONTROL_SCAN_MS >= 1.0f && CONTROL_SCAN_MS <= 50.0f, "CONTROL_SCAN_MS must be between 1 and 50");

// A fast turn of a knob arrives within this (to within 1 %). 160 ms from a model of a noisy 10 s turn: the worst
// output step is 1.40 codes per scan at 80 ms, 1.07 at 120, 0.87 at 160 and 0.74 at 200. To be checked by ear in
// stage 3, where fewer noisy reads may let it come down.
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
// Which polarity of the switch is CHAOS (a proposal until the switch is wired).
inline constexpr bool MODE_CHAOS_AT_HIGH_CODE = true;

// The ADS7830 channels (a proposal for the pedal and the switch; the knobs are CH0 to CH5).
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
