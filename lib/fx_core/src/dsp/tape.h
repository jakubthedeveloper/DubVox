#pragma once
#include <cstdint>

namespace fx::dsp {
// The tape the motor moves and the read head follows, in tape units. A tape position wraps around 2^32 (uint32_t), so
// a difference of positions is exact across the wrap.
//
// L, the tape between the write head and the read head. 2^30 and not 2^31: the fastest speed (a delay of 1 frame) is
// then 2^62 in 32.32 fixed point, so a difference of speeds fits an int64_t, and a difference of positions keeps a
// margin below the 2^32 wrap.
inline constexpr uint32_t TAPE_BETWEEN_HEADS = uint32_t{1} << 30;
}  // namespace fx::dsp
