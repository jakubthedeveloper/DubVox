#pragma once
#include <algorithm>
#include <cstddef>

#include "dsp/delay_line.h"
#include "dsp/frames.h"
#include "fx_config.h"

namespace fx::effects {
// The frames the delay buffer needs: the longest delay of either TIME end, plus what the ring buffer needs
// to read it back. An array size derived from the configuration.
inline constexpr size_t DELAY_MEMORY_FRAMES = fx::dsp::DelayLine::framesToHold(
    fx::dsp::framesForMs(std::max(fx::delay::TIME_AT_KNOB_MIN_MS, fx::delay::TIME_AT_KNOB_MAX_MS)));

// The memory the effects work in, owned by whoever builds the box (PSRAM on the device, a vector in tests).
// Pointers and sizes only: it owns nothing and the box never frees it. It may hold anything when handed over.
struct FxMemory {
    float* delayBuffer = nullptr;
    size_t delayBufferFrames = 0;
};
}  // namespace fx::effects
