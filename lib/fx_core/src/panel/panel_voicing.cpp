#include "panel/panel_voicing.h"

#include "fx_config.h"

namespace fx::panel {
namespace {
// Placeholder until the pedal formula; with the pedal unplugged that formula gives the same value.
float sendGainFor(float send) { return send; }

// Placeholder straight line until the exponential curve.
float delayMsFor(float time) {
    return onStraightLine(time, fx::delay::TIME_AT_KNOB_MIN_MS, fx::delay::TIME_AT_KNOB_MAX_MS);
}
}  // namespace

// The "precise" lerp (1 - t) a + t b: exact at both ends whichever end is larger, which a + t (b - a) is not.
float onStraightLine(float knob, float atKnobMin, float atKnobMax) {
    return (1.0f - knob) * atKnobMin + knob * atKnobMax;
}

fx::effects::FxParameters parametersFor(const PanelState& panel) {
    fx::effects::FxParameters parameters;
    parameters.sendGain = sendGainFor(panel.send);
    parameters.delayMs = delayMsFor(panel.time);
    return parameters;
}
}  // namespace fx::panel
