#include "core_memory.h"

#include <esp_heap_caps.h>

#include "device_config.h"

namespace fx::device {
namespace {
constexpr uint32_t INTERNAL_CAPS = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
constexpr uint32_t EXTERNAL_CAPS = MALLOC_CAP_SPIRAM;

uint32_t capsOf(MemoryKind kind) { return kind == MemoryKind::External ? EXTERNAL_CAPS : INTERNAL_CAPS; }
}  // namespace

HeapSnapshot internalHeap() {
    return {heap_caps_get_free_size(INTERNAL_CAPS), heap_caps_get_largest_free_block(INTERNAL_CAPS)};
}

PsramSnapshot psramHeap() { return {heap_caps_get_total_size(EXTERNAL_CAPS), heap_caps_get_free_size(EXTERNAL_CAPS)}; }

float* allocateBypassMemory() {
    constexpr size_t BYTES = bypass::DELAY_FRAMES * sizeof(float);
    return static_cast<float*>(heap_caps_malloc(BYTES, EXTERNAL_CAPS));
}

bool CoreMemory::allocate() {
    const auto requests = coreMemoryRequests();
    for (size_t i = 0; i < requests.size(); ++i) {
        blocks_[i] = heap_caps_malloc(requests[i].bytes, capsOf(requests[i].kind));
        if (blocks_[i] == nullptr) {
            failedRequest_ = requests[i].name;
            return false;
        }
    }
    return true;
}

const char* CoreMemory::failedRequest() const { return failedRequest_; }

void* CoreMemory::block(size_t index) const { return blocks_[index]; }

fx::effects::FxMemory CoreMemory::fxMemory() const { return fxMemoryFrom(blocks_); }
}  // namespace fx::device
