#pragma once
#include "effects/fx_parameters.h"
#include "panel/panel_state.h"

namespace fx::panel {
// What the panel means in physical units: the voicing of the box. Pure, so it can run once per block.
fx::effects::FxParameters parametersFor(const PanelState& panel);

// The value of a knob mapped on a straight line, exactly `atKnobMin` at 0 and `atKnobMax` at 1, whichever is larger.
float onStraightLine(float knob, float atKnobMin, float atKnobMax);

// The value of a knob mapped on an exponential curve (an equal ratio per turn), exactly `atKnobMin` at 0 and
// `atKnobMax` at 1, whichever is larger. Both ends must be above 0.
float onExponentialCurve(float knob, float atKnobMin, float atKnobMax);
}  // namespace fx::panel
