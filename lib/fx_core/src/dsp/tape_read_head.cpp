#include "dsp/tape_read_head.h"

#include <algorithm>

#include "dsp/tape.h"
#include "fx_hot.h"

namespace fx::dsp {
namespace {
constexpr uint32_t L = TAPE_BETWEEN_HEADS;
// At a steady speed the tape over D frames is L or L + 1 (the motor rounds its speed up): an excess of one unit is
// that rounding, not a place between frames, so it reads the whole frame.
constexpr uint32_t ROUNDING_EXCESS = 1;

// The position of the frame `framesBack` frames before now; 0 frames back is now, not written yet.
FX_HOT uint32_t positionAt(size_t framesBack, uint32_t now, const TapePositions& positions) {
    return framesBack == 0 ? now : positions.read(framesBack - 1);
}

// Where between the two frames the tape since is exactly L: linear in the positions, so the fraction is the excess
// over L as a share of the tape between the two frames.
FX_HOT float fractionOf(uint32_t excess, uint32_t span) {
    if (excess <= ROUNDING_EXCESS) return 0.0f;
    return static_cast<float>(excess) / static_cast<float>(span);
}
}  // namespace

// The read point m of frame n is where the tape since, the sum of the speeds of frames m + 1 .. n, is L. Position
// differences are exact across the wrap (uint32_t), and the tape the head spans stays far below 2^32.
FX_HOT std::optional<ReadPoint> TapeReadHead::follow(uint32_t now, const TapePositions& positions) {
    const size_t held = positions.held();
    if (held == 0) return std::nullopt;
    framesBack_ = std::min(framesBack_ + 1, held);
    uint32_t older = positionAt(framesBack_, now, positions);
    if (now - older < L) return std::nullopt;
    uint32_t newer = positionAt(framesBack_ - 1, now, positions);
    while (framesBack_ > 1 && now - newer >= L) {
        --framesBack_;
        older = newer;
        newer = positionAt(framesBack_ - 1, now, positions);
    }
    return ReadPoint{framesBack_, fractionOf(now - older - L, newer - older)};
}
}  // namespace fx::dsp
