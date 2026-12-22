#pragma once
#include <cstddef>

#include "dsp/delay_line.h"
#include "dsp/read_point.h"

namespace fx::dsp {
// The fractional read of a delay line: the straight line between the two frames around the read point. The one
// interpolator of the tape (T10: a cubic one was compared and not kept); another would sit behind the same three names.
class LinearInterpolator {
 public:
    // The frames read beyond the two around the read point, older than the older one and newer than the newer one.
    // The delay derives its longest and shortest delay from them: linear reads no further frame.
    static constexpr size_t OLDER_TAPS = 0;
    static constexpr size_t NEWER_TAPS = 0;

    // Called before the line's write, as readBeforeWrite is. At fraction 0 it is exactly the older frame.
    static float at(const DelayLine& line, ReadPoint point);
};
}  // namespace fx::dsp
