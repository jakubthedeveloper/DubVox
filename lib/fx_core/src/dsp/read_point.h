#pragma once
#include <cstddef>

namespace fx::dsp {
// Where a fractional read of a delay line falls, counted as DelayLine::readBeforeWrite counts: `framesBack` is the
// older of the two frames around the read point, and `fraction` (0 up to 1) is how far the point lies from it towards
// the newer frame. The delay is framesBack - fraction frames.
struct ReadPoint {
    size_t framesBack;
    float fraction;
};
}  // namespace fx::dsp
