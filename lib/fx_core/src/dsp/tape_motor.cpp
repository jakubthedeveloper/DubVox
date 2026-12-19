#include "dsp/tape_motor.h"

#include <algorithm>
#include <cstdint>

#include "fx_config.h"
#include "fx_hot.h"

namespace fx::dsp {
namespace {
// 32.32 fixed point: the integer part of the 64-bit position is its top 32 bits.
constexpr unsigned FRACTION_BITS = 32;
// L in 32.32.
constexpr uint64_t TAPE_BETWEEN_HEADS_FIXED = uint64_t{TAPE_BETWEEN_HEADS} << FRACTION_BITS;
// A speed deviation in fixed point with 32 fraction bits: 2^32.
constexpr float DEVIATION_ONE = 4294967296.0f;
constexpr float MAX_DEVIATION = fx::delay::TAPE_WOBBLE_MAX_DEPTH;
constexpr float INT32_LIMIT = 2147483648.0f;
static_assert(MAX_DEVIATION * DEVIATION_ONE < INT32_LIMIT, "a speed deviation in 0.32 must fit an int32_t");
// The fastest speed is that of a 1-frame delay, L in 32.32: its integer part must fit an int32_t too.
static_assert((TAPE_BETWEEN_HEADS_FIXED >> FRACTION_BITS) <= uint64_t{INT32_MAX},
              "the integer part of the fastest speed must fit an int32_t");

// Within +-TAPE_WOBBLE_MAX_DEPTH; NaN fails both comparisons and gives 0.
FX_HOT float keptWithinTheMaximum(float deviation) {
    if (deviation > MAX_DEVIATION) return MAX_DEVIATION;
    if (deviation < -MAX_DEVIATION) return -MAX_DEVIATION;
    return deviation == deviation ? deviation : 0.0f;
}

// The steady speed of a delay of `frames` whole frames: L / frames, rounded up, so the tape over `frames` frames is
// always L or L + 1 units and never L - 1 (the read head snaps an excess of 1 to the whole frame).
FX_HOT uint64_t steadySpeedOf(size_t frames) {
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
FX_HOT void TapeMotor::setTargetDelayFrames(size_t delayFrames) {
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

FX_HOT uint32_t TapeMotor::advance() {
    speed_ = speedFrom(targetSpeed_, glideShare_.next());
    position_ += speed_;
    return static_cast<uint32_t>(position_ >> FRACTION_BITS);
}

// Wow and flutter add their offset to the position step, never to speed_, which stays the glided motor speed that a
// new target starts from. The offset is a share of this frame's speed.
FX_HOT uint32_t TapeMotor::advance(float speedDeviation) {
    speed_ = speedFrom(targetSpeed_, glideShare_.next());
    position_ += speed_ + static_cast<uint64_t>(offsetFor(speedDeviation));
    return static_cast<uint32_t>(position_ >> FRACTION_BITS);
}

// d * speed as (d 2^32) (speed / 2^32), each truncated towards zero: the FPU's float-to-int32 truncation and one 32x32
// -> 64-bit multiply, with no float-to-int64 or int64-to-float conversion (each a libgcc call on the ESP32). Both
// factors fit an int32_t (the static_asserts above: |d| 2^32 <= 2.15e8, speed / 2^32 <= 2^30). Dropping the speed's
// fraction costs a relative error of at most 2^32 / speed of the offset (about 6e-5 at 1.5 s); d = 0 gives exactly 0.
// Both truncations go towards zero, so |offset| <= |d| speed: the tape is never slowed more than d says, and the
// memory's one headroom frame for rounding holds. The step stays positive: |d| <= TAPE_WOBBLE_MAX_DEPTH < 1.
FX_HOT int64_t TapeMotor::offsetFor(float speedDeviation) const {
    const float deviation = keptWithinTheMaximum(speedDeviation);
    const auto fixedDeviation = static_cast<int64_t>(static_cast<int32_t>(deviation * DEVIATION_ONE));
    return fixedDeviation * static_cast<int64_t>(static_cast<int32_t>(speed_ >> FRACTION_BITS));
}

FX_HOT uint64_t TapeMotor::speed() const { return speed_; }

// target + share (from - target): a one-pole on the speed (e.g. Smith, Introduction to Digital Filters, "One-pole"),
// with the share in float and the speed in integers. The share is below 1, so the product never passes the start; it
// truncates towards the target, so it never passes the target either, and a share of 0 gives the target exactly.
FX_HOT uint64_t TapeMotor::speedFrom(uint64_t target, float share) const {
    // The same result, without the float-to-int64 conversion (a libgcc call on the ESP32) once the glide has settled.
    if (share == 0.0f) return target;
    return target + static_cast<uint64_t>(static_cast<int64_t>(share * glideDistance_));
}
}  // namespace fx::dsp
