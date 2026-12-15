#pragma once
#include <cstddef>

#include "dsp/delay_line.h"
#include "dsp/read_point.h"

namespace fx::dsp {
// The fractional read of a delay line through the four frames around the read point: the cubic Hermite with
// Catmull-Rom slopes. Flatter than the linear read near the top of the band (0.918 of a 10 kHz sine at fraction 0.5,
// where the linear read keeps 0.76), at twice the reads. Its gain is at most 1 at every frequency and fraction, but a
// sample may overshoot: at most 1 + t (1 - t) <= 1.25 times the largest of the four frames (2/27 on a unit step).
class HermiteInterpolator {
 public:
    // The frames read beyond the two around the read point: one older than the older one and one newer than the
    // newer one.
    static constexpr size_t OLDER_TAPS = 1;
    static constexpr size_t NEWER_TAPS = 1;

    // Called before the line's write, as readBeforeWrite is. At fraction 0 it is exactly the older frame and reads no
    // other. A newer tap past the latest written frame is that frame (the line's edge hold), never a wrapped index.
    static float at(const DelayLine& line, ReadPoint point);
};
}  // namespace fx::dsp
