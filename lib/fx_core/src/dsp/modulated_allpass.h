#pragma once
#include <cstddef>

#include "dsp/delay_line.h"
#include "dsp/linear_interpolator.h"

namespace fx::dsp {
// A Schroeder allpass whose delay moves around a centre by up to an excursion, read between frames (linear
// interpolation), so the delay is a float number of frames: the modulated allpass of a reverb tank. At a whole-frame
// delay |H| = 1 at every frequency; between frames the interpolation only takes highs off, so it is stable at any
// delay. Memory from outside: framesNeeded(centre, excursion) frames. The delay is kept between 1 frame and the
// longest the memory holds, so a centre or excursion longer than the memory is shortened; on empty memory (null or
// 0 frames) it gives 0.
class ModulatedAllpass {
 public:
    // The frames the memory needs for the longest delay, centre plus excursion, and the frames the interpolator reads.
    static constexpr size_t framesNeeded(size_t centreDelayFrames, size_t excursionFrames) {
        return DelayLine::framesToHold(centreDelayFrames + excursionFrames + LinearInterpolator::OLDER_TAPS);
    }

    ModulatedAllpass(float* memory, size_t frames, size_t centreDelayFrames, size_t excursionFrames);
    ModulatedAllpass(const ModulatedAllpass&) = delete;
    ModulatedAllpass& operator=(const ModulatedAllpass&) = delete;

    void setGain(float gain);

    // One frame: the delay is the centre plus `offsetFrames`, kept within -excursion..+excursion (NaN gives
    // -excursion), read between frames.
    float process(float x, float offsetFrames);

    // What the line holds `framesBack` frames before the latest frame written (0 is the latest), kept within the
    // line: a reverb's output tap inside the allpass.
    float tap(size_t framesBack) const;

 private:
    DelayLine line_;
    float centre_;
    float shortest_;
    float longest_;
    float gain_ = 0.0f;
};
}  // namespace fx::dsp
