#include "dsp/xorshift_noise.h"

#include "fx_hot.h"

namespace fx::dsp {
namespace {
// Any non-zero state works; this one stands in for a seed of 0, where xorshift would stay at 0 for good.
constexpr uint32_t SEED_FOR_ZERO = 0x6C078965u;
// The top 24 bits of the state, as a whole number below 2^24 (exact in float), times 2^-23 give [0, 2).
constexpr unsigned DROPPED_BITS = 8;
constexpr float SCALE_TO_TWO = 1.0f / 8388608.0f;
// Moves [0, 2) down to [-1, 1).
constexpr float RANGE_OFFSET = 1.0f;
}  // namespace

XorshiftNoise::XorshiftNoise(uint32_t seed) : state_(seed != 0 ? seed : SEED_FOR_ZERO) {}

// xorshift32 with the shifts 13, 17, 5 (Marsaglia, "Xorshift RNGs", J. Stat. Software 8(14), 2003): period 2^32 - 1.
// Every step of the float is exact (k 2^-23 - 1 for k < 2^24), so the value is below 1 and never rounds up to it.
// Through int32_t, not straight from uint32_t: the device's FPU converts a signed integer in one instruction.
FX_HOT float XorshiftNoise::next() {
    state_ ^= state_ << 13;
    state_ ^= state_ >> 17;
    state_ ^= state_ << 5;
    return static_cast<float>(static_cast<int32_t>(state_ >> DROPPED_BITS)) * SCALE_TO_TWO - RANGE_OFFSET;
}
}  // namespace fx::dsp
