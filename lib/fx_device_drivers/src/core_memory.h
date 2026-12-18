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

// The internal RAM the plate is allocated from (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT).
HeapSnapshot internalHeap();

// The FX core's memory, allocated where the platform needs it. Lives as long as the firmware: never freed.
class CoreMemory {
 public:
    // Every request of coreMemoryRequests(), in order; stops at the first one that fails.
    bool allocate();
    // The name of the request that failed, or nullptr.
    const char* failedRequest() const;
    void* block(size_t index) const;
    fx::effects::FxMemory fxMemory() const;

 private:
    std::array<void*, CORE_MEMORY_BLOCKS> blocks_{};
    const char* failedRequest_ = nullptr;
};
}  // namespace fx::device
