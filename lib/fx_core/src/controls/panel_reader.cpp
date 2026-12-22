#include "controls/panel_reader.h"

namespace fx::controls {
namespace {
// The order of KNOB_CHANNELS.
enum Knob : size_t { SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE };
}  // namespace

fx::panel::DelayMode delayModeOf(SwitchPosition position, bool chaosAtHigh) {
    bool isChaos = (position == SwitchPosition::High) == chaosAtHigh;
    return isChaos ? fx::panel::DelayMode::Chaos : fx::panel::DelayMode::Song;
}

fx::panel::PanelState PanelReader::next(const std::array<uint8_t, ADC_CHANNELS>& codes) {
    auto knobAt = [&](size_t knob) { return knobs_[knob].next(codes[KNOB_CHANNELS[knob]]); };
    fx::panel::PanelState state;
    state.send = knobAt(SEND);
    state.time = knobAt(TIME);
    state.feedback = knobAt(FEEDBACK);
    state.level = knobAt(LEVEL);
    state.tone = knobAt(TONE);
    state.space = knobAt(SPACE);
    state.pedal = pedal_.next(codes[PEDAL_CHANNEL]);
    state.mode = delayModeOf(modeSwitch_.next(codes[MODE_CHANNEL]), MODE_CHAOS_AT_HIGH_CODE);
    return state;
}
}  // namespace fx::controls
