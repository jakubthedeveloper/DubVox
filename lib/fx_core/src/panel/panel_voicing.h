#pragma once
#include "effects/fx_parameters.h"
#include "panel/panel_state.h"

namespace fx::panel {
// What the panel means in physical units: the voicing of the box. Pure, so it can run once per block.
// A reading that is broken (NaN, outside 0..1, a mode that is neither SONG nor CHAOS) is first kept inside the knobs:
// NaN and anything below 0 read as 0 (the pedal down), anything above 1 as 1, an unknown mode as SONG.
fx::effects::FxParameters parametersFor(const PanelState& panel);

// The send gain the SEND knob asks for: fast at the start of the knob, slow at the end, a soft knee in the middle
// (SEND_CURVE_SLOPE_RATIO, SEND_KNEE_CENTER, SEND_KNEE_HALF_WIDTH). Exactly 0 at 0 and exactly 1 at 1, rising strictly.
float sendCurveFor(float send);

// The delay send from the SEND knob and the pedal: exactly `send` at pedal 1, exactly `pedalMin` at pedal 0.
float sendFor(float send, float pedal, float pedalMin);

// The value of a knob mapped on a straight line, exactly `atKnobMin` at 0 and `atKnobMax` at 1, whichever is larger.
float onStraightLine(float knob, float atKnobMin, float atKnobMax);

// The value of a knob mapped on an exponential curve (an equal ratio per turn), exactly `atKnobMin` at 0 and
// `atKnobMax` at 1, whichever is larger. Both ends must be above 0.
float onExponentialCurve(float knob, float atKnobMin, float atKnobMax);
}  // namespace fx::panel
