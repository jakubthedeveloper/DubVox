#pragma once

#include "dsp/tape_wobble.h"
#include "fx_config.h"

namespace fx::effects {
using LoopSaturation = fx::delay::LoopSaturation;
using DelayInterpolation = fx::delay::DelayInterpolation;

// The tape character of the delay's repeats in one place: wow, flutter and drift (relative speed deviations and their
// rates), the curve of the loop clip, the corner of the loop low-pass and the interpolation of the read between
// frames. A plain settings struct; the delay takes it once, when it is built, and keeps every value in range then. The
// device has one repeat sound, configured(), and no panel control for it; none() is the delay before the tape
// character, for the exact tests and to compare by ear.
struct TapeCharacter {
    float wowDepth;
    float wowRateHz;
    float flutterDepth;
    float flutterRateHz;
    float driftDepth;
    float driftHz;
    LoopSaturation saturation;
    float loopLowpassHz;
    // The fractional read of the delay line; anything but Hermite reads linearly.
    DelayInterpolation interpolation;

    // The fx_config.h values: the box on the device and in renders.
    static TapeCharacter configured();
    // No wow, flutter or drift, the knee (the T9a loop clip), the configured loop low-pass and the linear read: the
    // T9b delay bit for bit at the T9b corner. For the tests that check exact samples, timing or pitch.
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
