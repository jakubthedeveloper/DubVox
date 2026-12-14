#pragma once
#include <algorithm>
#include <cstddef>

#include "dsp/delay_line.h"
#include "dsp/frames.h"
#include "effects/plate_reverb.h"
#include "fx_config.h"

namespace fx::effects {
// The frames the delay buffer needs: the longest delay of either TIME end, plus what the ring buffer needs
// to read it back. An array size derived from the configuration.
inline constexpr size_t DELAY_MEMORY_FRAMES = fx::dsp::DelayLine::framesToHold(
    fx::dsp::framesForMs(std::max(fx::delay::TIME_AT_KNOB_MIN_MS, fx::delay::TIME_AT_KNOB_MAX_MS)));

// The frames the reverb buffer needs, derived by the plate, which cuts the buffer into slices for its lines.
inline constexpr size_t REVERB_MEMORY_FRAMES = PlateReverb::framesNeeded();

// The memory the effects work in, owned by whoever builds the box (a vector in tests). On the device the delay
// buffer is in PSRAM and the reverb buffer in internal RAM.
// Pointers and sizes only: it owns nothing and the box never frees it. It may hold anything when handed over.
struct FxMemory {
    float* delayBuffer = nullptr;
    size_t delayBufferFrames = 0;
    float* reverbBuffer = nullptr;
    size_t reverbBufferFrames = 0;
};
}  // namespace fx::effects
