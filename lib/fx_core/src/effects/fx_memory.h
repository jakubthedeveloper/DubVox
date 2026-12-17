#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

#include "dsp/delay_line.h"
#include "dsp/frames.h"
#include "effects/plate_reverb.h"
#include "effects/tape_delay.h"
#include "fx_config.h"

namespace fx::effects {
// The frames the delay buffer needs: the longest delay of either TIME end on the slowest tape wow and flutter can give
// (TAPE_WOBBLE_MAX_DEPTH slower, about 1 % more frames), with the frames the delay's interpolator reads older than the
// read point, and what the ring buffer needs to read them back. An array size derived from the configuration and the
// interpolator.
inline constexpr size_t DELAY_MEMORY_FRAMES =
    fx::dsp::DelayLine::framesToHold(TapeDelay::framesReadBackOnTheSlowestTape(
        fx::dsp::framesForMs(std::max(fx::delay::TIME_AT_KNOB_MIN_MS, fx::delay::TIME_AT_KNOB_MAX_MS))));

// The frames each piece of the reverb memory needs, derived by the plate, which cuts each piece into slices for its
// lines: the input diffusers with the left tank branch, and the right tank branch.
inline constexpr std::array<size_t, PlateReverb::MEMORY_PIECES> REVERB_MEMORY_PIECE_FRAMES = [] {
    std::array<size_t, PlateReverb::MEMORY_PIECES> frames{};
    for (size_t piece = 0; piece < PlateReverb::MEMORY_PIECES; ++piece) {
        frames[piece] = PlateReverb::framesNeeded(piece);
    }
    return frames;
}();

// The frames of all reverb pieces together.
inline constexpr size_t REVERB_MEMORY_FRAMES = [] {
    size_t total = 0;
    for (size_t frames : REVERB_MEMORY_PIECE_FRAMES) total += frames;
    return total;
}();

// The memory the effects work in, owned by whoever builds the box (a vector in tests). On the device the delay
// buffer and its tape positions are in PSRAM and the reverb pieces in internal RAM, each piece its own block (no block
// of internal RAM holds all of the reverb).
// Pointers and sizes only: it owns nothing and the box never frees it. It may hold anything when handed over.
struct FxMemory {
    float* delayBuffer = nullptr;
    // The tape position of every frame of the delay buffer: delayBufferFrames of them, one per frame.
    uint32_t* delayPositions = nullptr;
    size_t delayBufferFrames = 0;
    // The plate's pieces, each of at least REVERB_MEMORY_PIECE_FRAMES of its index.
    PlateReverb::Memory reverbPieces{};
};
}  // namespace fx::effects
