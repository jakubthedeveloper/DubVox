#pragma once
#include <cstddef>

#include "dsp/delay_line.h"

namespace fx::effects {
// The delay of the box: one repeat of what goes in, after the delay time. A plain integer read for now.
// Memory of fewer than two frames could only give a delay of 0, that is direct sound, so it counts as
// no memory and the delay gives silence.
class TapeDelay {
 public:
    // The shortest delay: 0 frames would be direct sound, and the box is wet only.
    static constexpr size_t SHORTEST_DELAY_FRAMES = 1;

    TapeDelay(float* memory, size_t frames);
    TapeDelay(const TapeDelay&) = delete;
    TapeDelay& operator=(const TapeDelay&) = delete;

    // Rounded to whole frames, then kept between SHORTEST_DELAY_FRAMES and the longest delay the memory holds.
    // A time that rounds to 0 frames, a negative time or NaN gives the shortest delay.
    void setDelayMs(float delayMs);

    float process(float input);

 private:
    fx::dsp::DelayLine line_;
    size_t delayFrames_ = SHORTEST_DELAY_FRAMES;
};
}  // namespace fx::effects
