#pragma once

namespace fx::effects {
// The settings of the effects in physical units, made from the panel once per block.
struct FxParameters {
    // How much of the voice goes into the effects, 0..1.
    float sendGain = 0.0f;
    float delayMs = 0.0f;
};
}  // namespace fx::effects
