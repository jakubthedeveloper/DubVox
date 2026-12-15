#include "effects/tape_character.h"

namespace fx::effects {
TapeCharacter TapeCharacter::configured() {
    return TapeCharacter{fx::delay::WOW_DEPTH,          fx::delay::WOW_RATE_HZ,       fx::delay::FLUTTER_DEPTH,
                         fx::delay::FLUTTER_RATE_HZ,    fx::delay::WOBBLE_DRIFT_DEPTH, fx::delay::WOBBLE_DRIFT_HZ,
                         fx::delay::HISS_LEVEL,         fx::delay::HISS_PLACEMENT,    fx::delay::LOOP_SATURATION,
                         fx::delay::DELAY_LOOP_LOWPASS_HZ};
}

// The rates and the placement are the configured ones: with every depth and the hiss level at 0 they change nothing.
TapeCharacter TapeCharacter::none() {
    TapeCharacter character = configured();
    character.wowDepth = 0.0f;
    character.flutterDepth = 0.0f;
    character.driftDepth = 0.0f;
    character.hissLevel = 0.0f;
    character.saturation = LoopSaturation::Knee;
    character.loopLowpassHz = fx::delay::DELAY_LOOP_LOWPASS_HZ;
    return character;
}

// One share for all three keeps their proportions; MAX / sum, as the delay scales a sum that is too large.
TapeCharacter TapeCharacter::withWobbleAtMaximum() const {
    const float sum = wobbleDepthSum();
    if (!(sum > 0.0f)) return *this;
    const float share = fx::delay::TAPE_WOBBLE_MAX_DEPTH / sum;
    TapeCharacter character = *this;
    character.wowDepth *= share;
    character.flutterDepth *= share;
    character.driftDepth *= share;
    return character;
}

float TapeCharacter::wobbleDepthSum() const { return wowDepth + flutterDepth + driftDepth; }

fx::dsp::TapeWobble::Settings TapeCharacter::wobble() const {
    return {wowDepth, wowRateHz, flutterDepth, flutterRateHz, driftDepth, driftHz};
}
}  // namespace fx::effects
