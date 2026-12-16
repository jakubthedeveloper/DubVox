#pragma once
#include <cstdint>

namespace fx::dsp {
// White noise from a 32-bit xorshift generator: uniform in [-1, 1), the same sequence for the same seed on every
// machine, so renders and tests repeat exactly. A seed of 0 (where xorshift would stay at 0) is replaced by a fixed
// non-zero one. Integer state: no denormal.
class XorshiftNoise {
 public:
    explicit XorshiftNoise(uint32_t seed);

    // One value, uniform in [-1, 1).
    float next();

 private:
    uint32_t state_;
};
}  // namespace fx::dsp
