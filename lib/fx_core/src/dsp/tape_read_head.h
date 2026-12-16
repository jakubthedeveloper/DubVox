#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>

#include "dsp/read_point.h"
#include "dsp/tape.h"
#include "dsp/tape_positions.h"

namespace fx::dsp {
// The read head of the tape: it finds the moment m whose frame was recorded TAPE_BETWEEN_HEADS of tape ago, from the
// positions the frames were recorded at. Monotonic: it steps on from where it was, about one frame per frame, at most
// about the ratio of the old delay to the new one during the fastest part of a glide to a shorter delay. Integer
// arithmetic on the positions; only the fraction is a float.
// The caller keeps the tape between the heads within the ring: at every speed the motor runs, TAPE_BETWEEN_HEADS of
// tape spans no more frames than the positions hold (TapeDelay keeps every target delay within its line). The no-value
// result is for the start-up wait; tape the ring no longer holds would also give no value and drop the repeat to 0.
class TapeReadHead {
 public:
    // Once per frame, before the frame is written, with the frame's position `now`. No value while the tape since the
    // first frame written is shorter than TAPE_BETWEEN_HEADS: the head waits there and never reads a frame not yet
    // written.
    std::optional<ReadPoint> follow(uint32_t now, const TapePositions& positions);

 private:
    // The older frame around the read point, in frames back from `now`. An integer: no denormal.
    size_t framesBack_ = 0;
};
}  // namespace fx::dsp
