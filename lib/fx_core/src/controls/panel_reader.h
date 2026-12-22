#pragma once
#include <array>
#include <cstdint>

#include "controls/knob_conditioner.h"
#include "controls/switch_decoder.h"
#include "fx_config.h"
#include "panel/panel_state.h"

namespace fx::controls {
// The polarity is an argument so the choice (MODE_CHAOS_AT_HIGH_CODE) lives in the configuration, not here.
fx::panel::DelayMode delayModeOf(SwitchPosition position, bool chaosAtHigh);

// All raw codes of one scan become a PanelState.
class PanelReader {
 public:
    // Once per scan, with the codes in channel order. Every field is finite and in its range for any codes.
    fx::panel::PanelState next(const std::array<uint8_t, ADC_CHANNELS>& codes);

 private:
    std::array<KnobConditioner, KNOB_CHANNELS.size()> knobs_;
    KnobConditioner pedal_{PEDAL_HEEL_CODE, PEDAL_TOE_CODE};
    SwitchDecoder modeSwitch_;
};
}  // namespace fx::controls
