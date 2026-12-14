#include "panel/panel_voicing.h"

#include <cmath>

#include "fx_config.h"

namespace fx::panel {
namespace {
// Placeholder until the pedal formula; with the pedal unplugged that formula gives the same value.
float sendGainFor(float send) { return send; }

// Placeholder straight line until the exponential curve.
float delayMsFor(float time) {
    return onStraightLine(time, fx::delay::TIME_AT_KNOB_MIN_MS, fx::delay::TIME_AT_KNOB_MAX_MS);
}

// Equal ratio per turn: an octave is the same turn of the knob anywhere on it.
float filterHzFor(float filter) {
    return onExponentialCurve(filter, fx::filter::FILTER_AT_KNOB_MIN_HZ, fx::filter::FILTER_AT_KNOB_MAX_HZ);
}

float focusFor(float focus) { return focus; }

// SPACE raises the level and the length of the reverb together (spec section 6); placeholder voicing.
float reverbLevelFor(float space) { return space; }

float reverbDecaySecondsFor(float space) {
    return onStraightLine(space, fx::plate::PLATE_DECAY_AT_SPACE_MIN_S, fx::plate::PLATE_DECAY_AT_SPACE_MAX_S);
}
}  // namespace

// The "precise" lerp (1 - t) a + t b: exact at both ends whichever end is larger, which a + t (b - a) is not.
float onStraightLine(float knob, float atKnobMin, float atKnobMax) {
    return (1.0f - knob) * atKnobMin + knob * atKnobMax;
}

// a (b / a)^t is exactly a at t = 0, but a * (b / a) need not round back to b, so the end at 1 is returned as given.
float onExponentialCurve(float knob, float atKnobMin, float atKnobMax) {
    if (knob == 1.0f) return atKnobMax;
    return atKnobMin * std::pow(atKnobMax / atKnobMin, knob);
}

fx::effects::FxParameters parametersFor(const PanelState& panel) {
    fx::effects::FxParameters parameters;
    parameters.sendGain = sendGainFor(panel.send);
    parameters.delayMs = delayMsFor(panel.time);
    parameters.filterHz = filterHzFor(panel.filter);
    parameters.focus = focusFor(panel.focus);
    parameters.reverbLevel = reverbLevelFor(panel.space);
    parameters.reverbDecaySeconds = reverbDecaySecondsFor(panel.space);
    return parameters;
}
}  // namespace fx::panel
