#pragma once
#include <cstddef>
#include <cstdint>

#include "dsp/smoother.h"
#include "dsp/tape.h"

namespace fx::dsp {
// The tape motor of the delay (the plan's Glide): a loop of tape runs past the write head and, TAPE_BETWEEN_HEADS
// later, the read head. The motor speed glides with inertia towards the speed that gives the target delay, so a TIME
// change slides the pitch of the repeats and never steps it. It reaches the target speed within 1 % in TIME_GLIDE_MS,
// and exactly (as an integer) once its glide share has flushed to 0.
// Speeds are 32.32 fixed point in tape units per frame; the position of a frame is the integer part, wrapping
// around 2^32.
class TapeMotor {
 public:
    // The motor runs at the speed of `delayFramesBeforeTheFirstTarget` until the first target arrives.
    explicit TapeMotor(size_t delayFramesBeforeTheFirstTarget);

    // Once per block: the delay that TIME asks for, in whole frames (0 counts as 1). The first call takes it at once;
    // later ones glide to it from the speed of the moment.
    void setTargetDelayFrames(size_t delayFrames);

    // One frame: the motor moves the tape on; gives this frame's tape position.
    uint32_t advance();

    // One frame with the tape moving `speedDeviation` faster than the motor speed (-0.01 is 1 % slower), as wow and
    // flutter move it: position += speed + speedDeviation * speed. The speed and its glide stay as they are; 0 gives
    // exactly advance(). Kept within +-TAPE_WOBBLE_MAX_DEPTH, so every step stays forward; NaN counts as 0.
    uint32_t advance(float speedDeviation);

    // The speed of the latest frame (32.32 fixed point, tape units per frame).
    uint64_t speed() const;

 private:
    int64_t offsetFor(float speedDeviation) const;
    uint64_t speedFrom(uint64_t target, float share) const;

    // The state; none of it can leave a denormal, for the reason beside each.
    // The speed of the latest frame (32.32): an integer.
    uint64_t speed_;
    // The speed of the target delay (32.32): an integer.
    uint64_t targetSpeed_;
    // The target delay in whole frames: an integer.
    size_t targetFrames_;
    // Whether a target has arrived yet (the first is taken at once): a flag.
    bool hasTarget_ = false;
    // The speed the glide started from minus the target, as a float: set once per target, never fed back.
    float glideDistance_ = 0.0f;
    // The share of the glide distance still to go, 1 at a new target, then a one-pole: flushed to exact 0.
    Smoother glideShare_;
    // The tape position (32.32), wrapping around 2^64: an integer; its integer part is the frame's position.
    uint64_t position_ = 0;
};
}  // namespace fx::dsp
