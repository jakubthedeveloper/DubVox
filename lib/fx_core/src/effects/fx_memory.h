#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "dsp/delay_line.h"
#include "dsp/frames.h"
#include "effects/plate_reverb.h"
#include "effects/tape_delay.h"
#include "fx_config.h"

namespace fx::effects {
// The frames the delay buffer needs: the longest delay of either TIME end on the slowest tape wow and flutter can give
// (TAPE_WOBBLE_MAX_DEPTH slower, about 1 % more frames), with the frames the delay's interpolators read older than the
// read point (the larger of the two, TapeDelay::OLDER_TAPS), and what the ring buffer needs to read them back. An
// array size derived from the configuration and the interpolators.
inline constexpr size_t DELAY_MEMORY_FRAMES =
    fx::dsp::DelayLine::framesToHold(TapeDelay::framesReadBackOnTheSlowestTape(
        fx::dsp::framesForMs(std::max(fx::delay::TIME_AT_KNOB_MIN_MS, fx::delay::TIME_AT_KNOB_MAX_MS))));

// The frames the reverb buffer needs, derived by the plate, which cuts the buffer into slices for its lines.
inline constexpr size_t REVERB_MEMORY_FRAMES = PlateReverb::framesNeeded();

// The memory the effects work in, owned by whoever builds the box (a vector in tests). On the device the delay
// buffer and its tape positions are in PSRAM and the reverb buffer in internal RAM.
// Pointers and sizes only: it owns nothing and the box never frees it. It may hold anything when handed over.
struct FxMemory {
    float* delayBuffer = nullptr;
    // The tape position of every frame of the delay buffer: delayBufferFrames of them, one per frame.
    uint32_t* delayPositions = nullptr;
    size_t delayBufferFrames = 0;
    float* reverbBuffer = nullptr;
    size_t reverbBufferFrames = 0;
};
}  // namespace fx::effects
