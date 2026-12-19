#pragma once
#include "fx_config.h"

namespace fx::effects {
// The settings of the effects in physical units, made from the panel once per block.
struct FxParameters {
    // How much of the voice goes into the effects, 0..1.
    float sendGain = 0.0f;
    float delayMs = 0.0f;
    // The gain of the delay repeats, 0..DELAY_LEVEL_MAX.
    float delayLevel = 0.0f;
    // The loop gain of the delay, 0..CHAOS_FEEDBACK_MAX (used from T9).
    float feedback = 0.0f;
    // The corner of the two TONE filters (on the repeats, and on the voice into the reverb).
    float toneHz = fx::tone::TONE_AT_KNOB_MIN_HZ;
    // 0..1: 0 exactly flat, 1 the high-pass alone.
    float toneAmount = 0.0f;
    // 0..1: 0 the plain high-pass, 1 the full resonance at its corner (strongest in the middle of the knob).
    float toneResonance = 0.0f;
    // 0..1, the level of the reverb added to the repeats.
    float reverbLevel = 0.0f;
    // The decay time (T60) of the reverb.
    float reverbDecaySeconds = fx::plate::PLATE_DECAY_AT_SPACE_MIN_S;
};
}  // namespace fx::effects
