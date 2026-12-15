#include "dsp/tape_motor.h"

#include <algorithm>

#include "fx_config.h"

namespace fx::dsp {
namespace {
// 32.32 fixed point: the integer part of the 64-bit position is its top 32 bits.
constexpr unsigned FRACTION_BITS = 32;
// L in 32.32.
constexpr uint64_t TAPE_BETWEEN_HEADS_FIXED = uint64_t{TAPE_BETWEEN_HEADS} << FRACTION_BITS;

// The steady speed of a delay of `frames` whole frames: L / frames, rounded up, so the tape over `frames` frames is
// always L or L + 1 units and never L - 1 (the read head snaps an excess of 1 to the whole frame).
uint64_t steadySpeedOf(size_t frames) {
    const uint64_t delay = std::max<uint64_t>(1, frames);
    return (TAPE_BETWEEN_HEADS_FIXED + delay - 1) / delay;
}
}  // namespace

TapeMotor::TapeMotor(size_t delayFramesBeforeTheFirstTarget)
    : speed_(steadySpeedOf(delayFramesBeforeTheFirstTarget)),
      targetSpeed_(speed_),
      targetFrames_(delayFramesBeforeTheFirstTarget) {
    glideShare_.setTimeMs(fx::delay::TIME_GLIDE_MS);
}

// The glide share restarts at 1 only when the whole-frame target changes, from the speed of the moment: a one-pole on
// the speed that stays continuous when a new target arrives mid-glide.
void TapeMotor::setTargetDelayFrames(size_t delayFrames) {
    if (hasTarget_ && delayFrames == targetFrames_) return;
    targetFrames_ = delayFrames;
    targetSpeed_ = steadySpeedOf(delayFrames);
    if (!hasTarget_) {
        hasTarget_ = true;
        speed_ = targetSpeed_;
        return;
    }
    glideDistance_ = static_cast<float>(static_cast<int64_t>(speed_ - targetSpeed_));
    glideShare_.reset(1.0f);
    glideShare_.setTarget(0.0f);
}

// T9c: wow and flutter add their offset to the position step (position_ += speed_ + offset), never to speed_, which
// stays the glided motor speed that a new target starts from.
uint32_t TapeMotor::advance() {
    speed_ = speedFrom(targetSpeed_, glideShare_.next());
    position_ += speed_;
    return static_cast<uint32_t>(position_ >> FRACTION_BITS);
}

uint64_t TapeMotor::speed() const { return speed_; }

// target + share (from - target): a one-pole on the speed (e.g. Smith, Introduction to Digital Filters, "One-pole"),
// with the share in float and the speed in integers. The share is below 1, so the product never passes the start; it
// truncates towards the target, so it never passes the target either, and a share of 0 gives the target exactly.
uint64_t TapeMotor::speedFrom(uint64_t target, float share) const {
    // The same result, without the float-to-int64 conversion (a libgcc call on the ESP32) once the glide has settled.
    if (share == 0.0f) return target;
    return target + static_cast<uint64_t>(static_cast<int64_t>(share * glideDistance_));
}
}  // namespace fx::dsp
