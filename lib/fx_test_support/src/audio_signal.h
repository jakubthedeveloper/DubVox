#pragma once
#include <cstddef>
#include <vector>

#include "fx_config.h"

namespace fx::test {
// Mono audio at fx::audio::SAMPLE_RATE_HZ, one float sample per frame, full scale is 1.0.
using Signal = std::vector<float>;

inline constexpr double PI = 3.14159265358979323846;
// The sample rate for the toolbox's double-precision arithmetic.
inline constexpr double SAMPLE_RATE_HZ_DOUBLE = fx::audio::SAMPLE_RATE_HZ;

// The number of frames that lasts `seconds`, rounded to the nearest frame (0 for negative times).
size_t framesFor(float seconds);

// A copy of `frames` frames from `start`, cut short at the end of the signal.
Signal slice(const Signal& signal, size_t start, size_t frames);
}  // namespace fx::test
