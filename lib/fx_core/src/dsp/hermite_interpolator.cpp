#include "dsp/hermite_interpolator.h"

namespace fx::dsp {
namespace {
// `by` frames newer than `framesBack`, saturating at 0: readBeforeWrite keeps 0 at the latest written frame, where an
// unsigned wrap would be kept at the longest delay and read the oldest frame.
size_t newerBy(size_t framesBack, size_t by) { return framesBack > by ? framesBack - by : 0; }
}  // namespace

// The 4-point, 3rd-order Hermite in its Catmull-Rom form (the "Hermite" interpolators of the musicdsp.org archive;
// Zoelzer, DAFX ch. 2, "Interpolation"), in Horner form: no division. At fraction 0 only the older frame is read: at
// a steady time that is every read, and the shortest delay relies on it.
float HermiteInterpolator::at(const DelayLine& line, ReadPoint point) {
    const float b = line.readBeforeWrite(point.framesBack);
    if (point.fraction == 0.0f) return b;
    const float a = line.readBeforeWrite(point.framesBack + 1);
    const float c = line.readBeforeWrite(newerBy(point.framesBack, 1));
    const float d = line.readBeforeWrite(newerBy(point.framesBack, 2));
    const float t = point.fraction;
    return b + 0.5f * t * ((c - a) + t * ((2.0f * a - 5.0f * b + 4.0f * c - d) + t * (3.0f * (b - c) + d - a)));
}
}  // namespace fx::dsp
