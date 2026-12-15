#pragma once

#include "dsp/tape_wobble.h"
#include "fx_config.h"

namespace fx::effects {
using HissPlacement = fx::delay::HissPlacement;
using LoopSaturation = fx::delay::LoopSaturation;

// The tape character of the delay's repeats, every candidate choice in one place: wow, flutter and drift (relative
// speed deviations and their rates), the hiss (a linear peak and where it joins the repeats), the curve of the loop
// clip and the corner of the loop low-pass. A plain settings struct; the delay takes it once, when it is built, and
// keeps every value in range then. Candidates exist only until Jakub picks one sound: the device has one repeat sound
// and no panel control for it.
struct TapeCharacter {
    float wowDepth;
    float wowRateHz;
    float flutterDepth;
    float flutterRateHz;
    float driftDepth;
    float driftHz;
    float hissLevel;
    HissPlacement hissPlacement;
    LoopSaturation saturation;
    float loopLowpassHz;

    // The fx_config.h values: the box on the device and in renders.
    static TapeCharacter configured();
    // No wow, flutter, drift or hiss, the knee and the configured loop low-pass: bit for bit the T9b delay. For the
    // tests that check exact samples, timing or pitch.
    static TapeCharacter none();

    // This character with wow, flutter and drift scaled by one share so they add up to TAPE_WOBBLE_MAX_DEPTH (the
    // fullest wobble the delay allows, in the same proportions); unchanged when none of them is above 0.
    TapeCharacter withWobbleAtMaximum() const;
    // wowDepth + flutterDepth + driftDepth: the most the tape's speed wavers, as a share of it.
    float wobbleDepthSum() const;
    // The wow, flutter and drift settings, as the tape's wobble takes them.
    fx::dsp::TapeWobble::Settings wobble() const;
};
}  // namespace fx::effects
