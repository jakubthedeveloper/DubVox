#include "dsp/linear_interpolator.h"

#include "fx_hot.h"

namespace fx::dsp {
// Linear interpolation between the two frames around the read point (the fractional delay line of e.g. Zoelzer, DAFX
// ch. 2, "Interpolation"). At fraction 0 the newer frame is not read: at a steady time that is every read, and with
// framesBack 1 the newer frame is the one not yet written.
FX_HOT float LinearInterpolator::at(const DelayLine& line, ReadPoint point) {
    const float older = line.readBeforeWrite(point.framesBack);
    if (point.fraction == 0.0f) return older;
    const float newer = line.readBeforeWrite(point.framesBack - 1);
    return older + point.fraction * (newer - older);
}
}  // namespace fx::dsp
