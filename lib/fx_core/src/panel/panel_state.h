#pragma once

namespace fx::panel {
enum class DelayMode { Song, Chaos };

// No pedal plugged in reads as fully open.
inline constexpr float PEDAL_UNPLUGGED = 1.0f;

// The eight panel controls at one moment, as the processor sees them. The knobs and the pedal
// are positions 0..1. VOLUME, DRY and BOOST are analog and are not here.
struct PanelState {
    float send = 0.0f;
    float time = 0.0f;
    float feedback = 0.0f;
    float filter = 0.0f;
    float focus = 0.0f;
    float space = 0.0f;
    float pedal = PEDAL_UNPLUGGED;
    DelayMode mode = DelayMode::Song;
};
}  // namespace fx::panel
