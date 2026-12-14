#pragma once
#include <cstddef>

#include "audio_signal.h"

namespace fx::test {
// Instrument-like test notes, built from harmonics of the fundamental. Every note starts at an
// exact zero, ends at zero, has its largest absolute sample equal to `level`, and is the same
// for the same arguments. These are starting points for listening, tuned by ear later.

// Only harmonics that stay below this frequency at all times are used.
inline constexpr float INSTRUMENT_TOP_HZ = 8000.0f;
// A fundamental below this is treated as this one when counting harmonics, to bound the work.
inline constexpr float INSTRUMENT_MIN_F0_HZ = 20.0f;

// Vowel "ah": vibrato on the fundamental and three formants shaping the harmonics.
inline constexpr float VOWEL_VIBRATO_DEPTH = 0.01f;
inline constexpr float VOWEL_VIBRATO_HZ = 5.5f;
inline constexpr float VOWEL_ATTACK_SECONDS = 0.08f;
inline constexpr float VOWEL_RELEASE_SECONDS = 0.15f;
inline constexpr float VOWEL_FLOOR_GAIN = 0.01f;
struct Formant {
    float centreHz;
    float bandwidthHz;
    float gain;
};
inline constexpr Formant VOWEL_FORMANTS[] = {{730.0f, 90.0f, 1.0f}, {1090.0f, 110.0f, 0.5f}, {2440.0f, 170.0f, 0.25f}};

// Melodica (free reed): odd harmonics strong, even harmonics at half, plus a little breath noise.
inline constexpr float MELODICA_EVEN_HARMONIC_GAIN = 0.5f;
inline constexpr float MELODICA_BREATH_RATIO = 0.01f;
inline constexpr unsigned MELODICA_BREATH_SEED = 1;
inline constexpr float MELODICA_ATTACK_SECONDS = 0.03f;
inline constexpr float MELODICA_RELEASE_SECONDS = 0.06f;

// Pluck: harmonic n dies away with a time constant of PLUCK_DECAY_SECONDS / n.
inline constexpr float PLUCK_DECAY_SECONDS = 0.5f;
inline constexpr float PLUCK_ATTACK_SECONDS = 0.001f;
inline constexpr float PLUCK_RELEASE_SECONDS = 0.01f;

Signal vowel(size_t frames, float f0Hz, float level, float vibratoDepth = VOWEL_VIBRATO_DEPTH);
Signal melodica(size_t frames, float f0Hz, float level);
Signal pluck(size_t frames, float f0Hz, float level);
}  // namespace fx::test
