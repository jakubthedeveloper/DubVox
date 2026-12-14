#pragma once

#include "fx_config.h"

namespace fx::dsp {
// Exactly 0 when |x| is below EXACT_ZERO_BELOW, otherwise x bit for bit; NaN fails the compare and passes, so
// other tests still see it. For every value stored and fed back from one sample to the next: a decaying state then
// ends in exact zeros, where a float recursion would stick at a denormal forever (the classic remedy, e.g. Laurent
// de Soras, "Denormal numbers in floating point signal processing applications", 2005). Plain compares, no division,
// no `double` and no processor flush-to-zero mode, so the flush behaves the same on the host and the ESP32 (the
// arithmetic around it is not bit-identical: the device build fuses multiply-adds).
// One compare on the magnitude (std::fabs is not constexpr in C++17). At -O2 on the host GCC makes it branch-free
// selects, where two compares joined by && became two branches that noise mispredicts. The esp32dev build (-Os)
// keeps two short branches, which cost little on the LX6 (no branch predictor).
constexpr float flushToZero(float x) {
    const float magnitude = x < 0.0f ? -x : x;
    return magnitude < fx::audio::EXACT_ZERO_BELOW ? 0.0f : x;
}
}  // namespace fx::dsp
