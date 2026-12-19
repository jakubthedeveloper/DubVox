#include "panel/panel_voicing.h"

#include <cmath>

#include "fx_config.h"
#include "fx_hot.h"

namespace fx::panel {
namespace {
// Equal ratio per turn of the knob, so a musical ratio of times is the same turn anywhere on it. Since 2026-12-18 the
// knob is a speed: the delay shortens as it turns up, so the knob's minimum gives the longer end of the two.
FX_HOT float delayMsFor(float time) {
    return onExponentialCurve(time, fx::delay::TIME_AT_KNOB_MAX_MS, fx::delay::TIME_AT_KNOB_MIN_MS);
}

// An audio taper: most of the useful range is not in the bottom quarter of the knob. Exact at both ends.
FX_HOT float delayLevelFor(float level) {
    return fx::delay::DELAY_LEVEL_MAX * std::pow(level, fx::delay::LEVEL_CURVE_EXPONENT);
}

// Below FEEDBACK_SHARED_KNOB_RANGE both modes are the same line; above it each goes on to its own limit.
FX_HOT float feedbackFor(float feedbackKnob, DelayMode mode) {
    const float range = fx::delay::FEEDBACK_SHARED_KNOB_RANGE;
    if (feedbackKnob <= range) return onStraightLine(feedbackKnob / range, 0.0f, fx::delay::FEEDBACK_AT_SHARED_TOP);
    const float limit = mode == DelayMode::Song ? fx::delay::SONG_FEEDBACK_MAX : fx::delay::CHAOS_FEEDBACK_MAX;
    return onStraightLine((feedbackKnob - range) / (1.0f - range), fx::delay::FEEDBACK_AT_SHARED_TOP, limit);
}

// Equal ratio per turn, so an octave is the same turn of the knob anywhere on it.
FX_HOT float toneHzFor(float tone) {
    return onExponentialCurve(tone, fx::tone::TONE_AT_KNOB_MIN_HZ, fx::tone::TONE_AT_KNOB_MAX_HZ);
}

// A straight line: the share of the high-pass in TONE's blend grows evenly with the knob, while the corner rises in
// octaves; at the minimum the box is exactly flat.
FX_HOT float toneAmountFor(float tone) { return tone; }

// The resonance of the TONE filter is full in the middle of the knob and exactly 0 at both ends: 4 t (1 - t).
FX_HOT float toneResonanceFor(float tone) { return 4.0f * tone * (1.0f - tone); }

// Trial (2026-12-18): SPACE sets only the level of the reverb; its length is always the longest. (The spec, section 6,
// has SPACE raise the level and the length together; the straight line from PLATE_DECAY_AT_SPACE_MIN_S is the way back.)
// The level is an audio taper, so the lower half of the knob is gentle; exact at both ends. A reading outside the knob, or NaN, gives none below and full
// above, so the plate always gets a level it can take.
FX_HOT float reverbLevelFor(float space) {
    if (!(space > 0.0f)) return 0.0f;
    if (space >= 1.0f) return 1.0f;
    return std::pow(space, fx::plate::SPACE_LEVEL_CURVE_EXPONENT);
}

FX_HOT float reverbDecaySecondsFor() { return fx::plate::PLATE_DECAY_AT_SPACE_MAX_S; }

// A knob reading kept in 0..1: NaN and anything below 0 give 0 (the knob at its minimum, the pedal down, which sends
// least), anything above 1 gives 1. The core does not trust the panel it is given.
FX_HOT float withinTheKnob(float reading) {
    if (!(reading > 0.0f)) return 0.0f;
    if (reading > 1.0f) return 1.0f;
    return reading;
}

// Every knob and the pedal kept within 0..1, and a mode that is not CHAOS is SONG, the one that never self-oscillates.
// A reading in range is unchanged, bit for bit.
FX_HOT PanelState panelWithinTheKnobs(const PanelState& reading) {
    PanelState panel;
    panel.send = withinTheKnob(reading.send);
    panel.time = withinTheKnob(reading.time);
    panel.feedback = withinTheKnob(reading.feedback);
    panel.level = withinTheKnob(reading.level);
    panel.tone = withinTheKnob(reading.tone);
    panel.space = withinTheKnob(reading.space);
    panel.pedal = withinTheKnob(reading.pedal);
    panel.mode = reading.mode == DelayMode::Chaos ? DelayMode::Chaos : DelayMode::Song;
    return panel;
}
}  // namespace

// The "precise" lerp (1 - t) a + t b: exact at both ends whichever end is larger, which a + t (b - a) is not.
FX_HOT float onStraightLine(float knob, float atKnobMin, float atKnobMax) {
    return (1.0f - knob) * atKnobMin + knob * atKnobMax;
}

// a (b / a)^t is exactly a at t = 0, but a * (b / a) need not round back to b, so the end at 1 is returned as given.
FX_HOT float onExponentialCurve(float knob, float atKnobMin, float atKnobMax) {
    if (knob == 1.0f) return atKnobMax;
    return atKnobMin * std::pow(atKnobMax / atKnobMin, knob);
}

// The integral of a slope that goes from SEND_CURVE_SLOPE_RATIO to 1 through a smoothstep over the knee (the integral
// of the smoothstep, 3u^2 - 2u^3, is u^3 - u^4 / 2 of the knee's width), divided by its value at 1 so the curve ends
// at exactly 1.
namespace {
FX_HOT constexpr float integralOfTheSlopeAt(float x) {
    constexpr float KNEE_START = fx::delay::SEND_KNEE_CENTER - fx::delay::SEND_KNEE_HALF_WIDTH;
    constexpr float KNEE_WIDTH = 2.0f * fx::delay::SEND_KNEE_HALF_WIDTH;
    float flattened = 0.0f;  // the integral of the smoothstep from 0 to x: 0 before the knee, then growing
    if (x <= KNEE_START) {
        flattened = 0.0f;
    } else if (x < KNEE_START + KNEE_WIDTH) {
        const float u = (x - KNEE_START) / KNEE_WIDTH;
        flattened = KNEE_WIDTH * (u * u * u - 0.5f * u * u * u * u);
    } else {
        flattened = 0.5f * KNEE_WIDTH + (x - KNEE_START - KNEE_WIDTH);
    }
    return fx::delay::SEND_CURVE_SLOPE_RATIO * x + (1.0f - fx::delay::SEND_CURVE_SLOPE_RATIO) * flattened;
}
}  // namespace

FX_HOT float sendCurveFor(float send) {
    if (!(send > 0.0f)) return 0.0f;
    if (send >= 1.0f) return 1.0f;
    constexpr float AT_THE_TOP = integralOfTheSlopeAt(1.0f);
    return integralOfTheSlopeAt(send) / AT_THE_TOP;
}

FX_HOT float sendFor(float send, float pedal, float pedalMin) { return onStraightLine(pedal, pedalMin, send); }

FX_HOT fx::effects::FxParameters parametersFor(const PanelState& reading) {
    const PanelState panel = panelWithinTheKnobs(reading);
    fx::effects::FxParameters parameters;
    parameters.sendGain = sendFor(sendCurveFor(panel.send), panel.pedal, fx::delay::PEDAL_MIN);
    parameters.delayMs = delayMsFor(panel.time);
    parameters.feedback = feedbackFor(panel.feedback, panel.mode);
    parameters.delayLevel = delayLevelFor(panel.level);
    parameters.toneHz = toneHzFor(panel.tone);
    parameters.toneAmount = toneAmountFor(panel.tone);
    parameters.toneResonance = toneResonanceFor(panel.tone);
    parameters.reverbLevel = reverbLevelFor(panel.space);
    parameters.reverbDecaySeconds = reverbDecaySecondsFor();
    return parameters;
}
}  // namespace fx::panel
