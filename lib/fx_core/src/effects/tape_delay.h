#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>

#include "dsp/delay_line.h"
#include "dsp/limiter.h"
#include "dsp/linear_interpolator.h"
#include "dsp/one_pole_highpass.h"
#include "dsp/one_pole_lowpass.h"
#include "dsp/read_point.h"
#include "dsp/smoother.h"
#include "dsp/tape_motor.h"
#include "dsp/tape_positions.h"
#include "dsp/tape_read_head.h"
#include "dsp/tape_wobble.h"
#include "effects/tape_character.h"
#include "fx_config.h"

namespace fx::effects {
// The delay of the box, everything of it in one place: the send (smoothed gain, then a high-pass that cuts the low
// end), the feedback loop (the line, a low-pass and a high-pass that only cut, the smoothed loop gain, a limiter that
// turns a build-up down, holding its peak for one pass, and a saturation curve that bounds the level), and LEVEL
// (smoothed) on the repeats, outside the loop. The first repeat is the sent voice; each later one has been once more
// through the loop filters, so it is darker and thinner.
// TIME runs a tape motor (TapeMotor): the speed glides towards the speed of the new time, the read head follows the
// tape (TapeReadHead), and the line is read between frames (LinearInterpolator). So a TIME change slides the pitch of
// the repeats (down when the time gets longer, up when shorter) and never clicks; once the glide has settled, the read
// is on whole frames again.
// The tape character (TapeCharacter, taken once when the delay is built) makes the repeats sound like tape: wow,
// flutter and drift move the tape a little faster and slower (both heads see it, so a repeat's pitch moves by the
// speed now over the speed when it was recorded), the loop clip is the cubic saturation (a soft third harmonic on every
// repeat) and the loop low-pass takes the character's corner. With TapeCharacter::none() at the T9b corner the delay
// is the T9b delay, but for the glides of SEND, FEEDBACK and LEVEL, two-stage since T16a.
// Each setting takes effect at once the first time it is set (a new box starts at its first panel), then glides. The
// three gains glide in two one-poles in a row (TwoStageSmoother), an S-curve that starts flat, so a block-by-block move
// of the panel never kinks their slope; each is within 1 % of a step after its smoothing time.
// Memory of fewer than two frames could only give a delay of 0, that is direct sound, so it counts as no memory and
// the delay gives silence, as do no tape positions.
// Cost: the read head steps about one frame per sample, and up to about the ratio of the old delay to the new one
// during the fastest part of a glide to a shorter time. The configured TIME ends are 30 times apart; the head's
// measured peak between them is 24 frames in one sample (the glide integral gives 23.7; the tests allow 31). The ratio
// of the ends is capped in tape_delay.cpp. That bound assumes targets inside the TIME ends: setDelayMs accepts down to
// SHORTEST_DELAY_FRAMES, and a glide from 1.5 s to 1 frame scans all 66,000 frames of the old tape in about 75 samples
// (up to about 1,700 in one sample and 64,000 in one block, from a double model), so TIME must stay inside its ends.
class TapeDelay {
 public:
    // The fractional read of the line; a cubic interpolator may replace this one.
    using Interpolator = fx::dsp::LinearInterpolator;
    // A frame for the float rounding of the wow offset and the integer tape positions: without it, an exhaustive search
    // finds delays one frame short (for example 99 frames at a depth of 0.01).
    static constexpr size_t ROUNDING_FRAMES = 1;

    // The shortest delay: 0 frames would be direct sound, and the box is wet only. The interpolator's newer taps
    // must have been written before they are read.
    static constexpr size_t SHORTEST_DELAY_FRAMES = 1 + Interpolator::NEWER_TAPS;

    // The frames back the line is read for a delay of `delayFrames` when wow and flutter slow the tape by up to
    // TAPE_WOBBLE_MAX_DEPTH: at a speed v (1 - depth) the tape between the heads spans D / (1 - depth) frames. The
    // ceiling of that, one frame for the rounding of the offset and of the integer positions, and the interpolator's
    // older taps. In double, at compile time for the memory size and once in the constructor; never per sample.
    static constexpr size_t framesReadBackOnTheSlowestTape(size_t delayFrames) {
        const double frames =
            static_cast<double>(delayFrames) / (1.0 - static_cast<double>(fx::delay::TAPE_WOBBLE_MAX_DEPTH));
        const auto whole = static_cast<size_t>(frames);
        const size_t ceiling = static_cast<double>(whole) < frames ? whole + 1 : whole;
        return ceiling + ROUNDING_FRAMES + Interpolator::OLDER_TAPS;
    }

    // `memory` and `positions` each of `frames` frames (FxMemory::delayBuffer and delayPositions). The tape character
    // is taken once, here, and kept in range (see tape_delay.cpp); TapeCharacter::none() gives the T9b delay (with
    // T16a's two-stage gain glides).
    TapeDelay(float* memory, uint32_t* positions, size_t frames, const TapeCharacter& character);
    TapeDelay(const TapeDelay&) = delete;
    TapeDelay& operator=(const TapeDelay&) = delete;

    // Each once per block. Separate setters, so each states its own range.

    // Rounded to whole frames, then kept between SHORTEST_DELAY_FRAMES and the longest delay the memory holds.
    // A time that rounds to 0 frames, a negative time or NaN gives the shortest delay. The target of the tape motor:
    // the first one is taken at once, later ones glide over TIME_GLIDE_MS.
    void setDelayMs(float delayMs);
    // The gain of the voice into the delay (SEND and the pedal), smoothed over SEND_SMOOTHING_MS. Kept between 0 and
    // 1; negative and NaN give 0.
    void setSendGain(float sendGain);
    // The loop gain, smoothed over FEEDBACK_SMOOTHING_MS. Kept between 0 and CHAOS_FEEDBACK_MAX; negative and NaN give
    // 0. Below 1 the repeats die out; above it the loop self-oscillates, held at the loop limiter's threshold.
    void setFeedback(float loopGain);
    // The gain of the repeats, smoothed over LEVEL_SMOOTHING_MS. Kept between 0 and DELAY_LEVEL_MAX; negative and NaN
    // give 0.
    void setLevel(float level);

    // One sample of voice in, one sample of repeats out.
    float process(float voice);

 private:
    // The delay's memory, as the public constructor gets it.
    struct Memory {
        float* samples = nullptr;
        uint32_t* positions = nullptr;
        size_t frames = 0;
    };
    static Memory usable(Memory memory);
    TapeDelay(Memory memory, const TapeCharacter& character);

    size_t delayFramesFor(float delayMs) const;
    static size_t longestDelayOf(const fx::dsp::DelayLine& line, bool wobbles);
    float loopInput(float voice, float repeat);
    float sent(float voice);
    float repeatAt(const std::optional<fx::dsp::ReadPoint>& point) const;
    float fedBack(float repeat);
    float limited(float loop);
    float saturated(float loop) const;
    float atLevel(float repeat);

    fx::dsp::DelayLine line_;
    // The longest delay TIME may ask for on this line, with the wobble's headroom when the tape wobbles.
    size_t longestDelay_;
    // The tape position each frame of the line was recorded at: integers, no denormal.
    fx::dsp::TapePositions positions_;
    // The motor: its speed and position are integers, and its glide share is flushed to exact 0.
    fx::dsp::TapeMotor motor_{SHORTEST_DELAY_FRAMES};
    // The read head: its frame is an integer, and its fraction is computed anew each frame, never fed back.
    fx::dsp::TapeReadHead head_;
    // Wow, flutter and drift: the oscillators stay on the unit circle, the drift's low-pass is flushed to exact 0.
    fx::dsp::TapeWobble wobble_;
    bool limitsLoop_;
    fx::dsp::Limiter loopLimiter_{fx::delay::DELAY_LOOP_LIMITER_THRESHOLD,
                                  fx::delay::DELAY_LOOP_LIMITER_RELEASE_MS};
    LoopSaturation saturation_;
    // The three gains glide in two stages, so a change of the target never kinks their slope (a one-pole's kink at
    // every block boundary is a click where the output is quiet). Each stage is flushed: a target of 0 ends in exact 0.
    fx::dsp::TwoStageSmoother sendGain_;
    fx::dsp::OnePoleHighpass sendHighpass_;
    fx::dsp::OnePoleLowpass loopLowpass_;
    fx::dsp::OnePoleHighpass loopHighpass_;
    fx::dsp::TwoStageSmoother feedback_;
    fx::dsp::TwoStageSmoother level_;
};
}  // namespace fx::effects
