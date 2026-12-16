#include "controls/panel_reader.h"

namespace fx::controls {
fx::panel::DelayMode delayModeOf(SwitchPosition position, bool chaosAtHigh) {
    bool isChaos = (position == SwitchPosition::High) == chaosAtHigh;
    return isChaos ? fx::panel::DelayMode::Chaos : fx::panel::DelayMode::Song;
}

fx::panel::PanelState PanelReader::next(const std::array<uint8_t, ADC_CHANNELS>& codes) {
    std::array<float, KNOB_CHANNELS.size()> positions{};
    for (size_t knob = 0; knob < knobs_.size(); ++knob) {
        positions[knob] = knobs_[knob].next(codes[KNOB_CHANNELS[knob]]);
    }
    fx::panel::PanelState state;
    state.send = positions[0];
    state.time = positions[1];
    state.feedback = positions[2];
    state.level = positions[3];
    state.tone = positions[4];
    state.space = positions[5];
    state.pedal = fx::panel::PEDAL_UNPLUGGED;
    state.mode = delayModeOf(modeSwitch_.next(codes[MODE_CHANNEL]), MODE_CHAOS_AT_HIGH_CODE);
    return state;
}
}  // namespace fx::controls
