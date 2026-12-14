#pragma once
#include <cstddef>

#include "fx_config.h"

namespace fx::dsp {
inline constexpr float MS_PER_SECOND = 1000.0f;

// round(ms * SAMPLE_RATE_HZ / 1000), the whole frames closest to a time. In float: `double` is a software call
// on the ESP32. std::round is not constexpr in C++17, so it adds 0.5 and truncates. Anything not above 0
// (negative or NaN) is 0 frames, so the cast to size_t is always defined.
constexpr size_t framesForMs(float ms) {
    if (!(ms > 0.0f)) return 0;
    return static_cast<size_t>(ms * static_cast<float>(fx::audio::SAMPLE_RATE_HZ) / MS_PER_SECOND + 0.5f);
}
}  // namespace fx::dsp
