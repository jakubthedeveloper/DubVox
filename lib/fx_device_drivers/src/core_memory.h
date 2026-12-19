#pragma once
#include <array>
#include <cstddef>

#include "device/memory_plan.h"
#include "effects/fx_memory.h"

namespace fx::device {
struct HeapSnapshot {
    size_t internalFree;
    size_t internalLargest;
};

struct PsramSnapshot {
    size_t total;
    size_t free;
};

// The PSRAM in the heap; both 0 when the chip was not detected at startup.
PsramSnapshot psramHeap();

// The internal RAM the plate is allocated from (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT).
HeapSnapshot internalHeap();

// The bypass delay's memory (bypass::DELAY_FRAMES floats) in PSRAM, never freed; nullptr when it does not fit. Taken
// after the core's memory, which comes first.
float* allocateBypassMemory();

// The FX core's memory, allocated where the platform needs it. Lives as long as the firmware: never freed.
class CoreMemory {
 public:
    // Every request of coreMemoryRequests(), in order; stops at the first one that fails.
    bool allocate();
    // The name of the request that failed, or nullptr.
    const char* failedRequest() const;
    void* block(size_t index) const;
    const std::array<void*, CORE_MEMORY_BLOCKS>& blocks() const { return blocks_; }
    fx::effects::FxMemory fxMemory() const;

 private:
    std::array<void*, CORE_MEMORY_BLOCKS> blocks_{};
    const char* failedRequest_ = nullptr;
};
}  // namespace fx::device
