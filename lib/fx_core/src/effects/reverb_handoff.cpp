#include "effects/reverb_handoff.h"

#include <algorithm>

#include "fx_hot.h"

namespace fx::effects {
// The release of a count publishes the slot written before it; the other side's acquire of the count sees the slot.
FX_HOT bool ReverbHandoff::exchange(float* block, size_t frames, const ReverbSettings& settings) {
    const uint32_t given = given_.load(std::memory_order_relaxed);
    const uint32_t unfinished = given - finished_.load(std::memory_order_acquire);
    if (unfinished >= SLOTS) {
        std::fill(block, block + frames, 0.0f);
        lateBlocks_.store(lateBlocks_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
        return false;
    }
    Slot& slot = slots_[given % SLOTS];
    std::swap_ranges(block, block + frames, slot.samples.begin());
    std::fill(slot.samples.begin() + static_cast<std::ptrdiff_t>(frames), slot.samples.end(), 0.0f);
    slot.frames = frames;
    slot.settings = settings;
    given_.store(given + 1, std::memory_order_release);
    return true;
}

FX_HOT bool ReverbHandoff::processNext(PlateReverb& plate) {
    const uint32_t finished = finished_.load(std::memory_order_relaxed);
    if (given_.load(std::memory_order_acquire) == finished) return false;
    Slot& slot = slots_[finished % SLOTS];
    plate.set(slot.settings.level, slot.settings.decaySeconds);
    for (size_t i = 0; i < slot.frames; ++i) slot.samples[i] = plate.process(slot.samples[i]);
    finished_.store(finished + 1, std::memory_order_release);
    return true;
}
}  // namespace fx::effects
