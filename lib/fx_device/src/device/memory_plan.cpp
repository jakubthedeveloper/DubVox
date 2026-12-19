#include "device/memory_plan.h"

#include "device_config.h"

namespace fx::device {
namespace {
constexpr size_t DELAY_SAMPLES = 0;
constexpr size_t DELAY_POSITIONS = 1;
constexpr size_t FIRST_PLATE_PIECE = 2;

// The names are literals: the plate pieces are named by hand to keep the request table free of string building.
constexpr const char* PLATE_PIECE_NAMES[] = {"plate-piece-0", "plate-piece-1"};
static_assert(sizeof(PLATE_PIECE_NAMES) / sizeof(PLATE_PIECE_NAMES[0]) == fx::effects::PlateReverb::MEMORY_PIECES,
              "every plate piece needs a name");

bool isIn(uintptr_t address, uintptr_t start, uintptr_t end) { return address >= start && address < end; }
}  // namespace

std::array<MemoryRequest, CORE_MEMORY_BLOCKS> coreMemoryRequests() {
    std::array<MemoryRequest, CORE_MEMORY_BLOCKS> requests{};
    requests[DELAY_SAMPLES] = {"delay-samples", fx::effects::DELAY_MEMORY_FRAMES * sizeof(float), MemoryKind::External};
    requests[DELAY_POSITIONS] = {"delay-positions", fx::effects::DELAY_MEMORY_FRAMES * sizeof(uint32_t),
                                 MemoryKind::External};
    for (size_t piece = 0; piece < fx::effects::PlateReverb::MEMORY_PIECES; ++piece) {
        requests[FIRST_PLATE_PIECE + piece] = {PLATE_PIECE_NAMES[piece],
                                               fx::effects::REVERB_MEMORY_PIECE_FRAMES[piece] * sizeof(float),
                                               MemoryKind::Internal};
    }
    return requests;
}

fx::effects::FxMemory fxMemoryFrom(const std::array<void*, CORE_MEMORY_BLOCKS>& blocks) {
    fx::effects::FxMemory memory;
    memory.delayBuffer = static_cast<float*>(blocks[DELAY_SAMPLES]);
    memory.delayPositions = static_cast<uint32_t*>(blocks[DELAY_POSITIONS]);
    memory.delayBufferFrames = fx::effects::DELAY_MEMORY_FRAMES;
    for (size_t piece = 0; piece < fx::effects::PlateReverb::MEMORY_PIECES; ++piece) {
        memory.reverbPieces[piece].buffer = static_cast<float*>(blocks[FIRST_PLATE_PIECE + piece]);
        memory.reverbPieces[piece].frames = fx::effects::REVERB_MEMORY_PIECE_FRAMES[piece];
    }
    return memory;
}

MemoryRegion regionOf(uintptr_t address) {
    if (isIn(address, EXTERNAL_RAM_START, EXTERNAL_RAM_END)) return MemoryRegion::External;
    if (isIn(address, INTERNAL_RAM_START, INTERNAL_RAM_END)) return MemoryRegion::Internal;
    return MemoryRegion::Other;
}

const char* nameOf(MemoryRegion region) {
    switch (region) {
        case MemoryRegion::External: return "external";
        case MemoryRegion::Internal: return "internal";
        case MemoryRegion::Other: break;
    }
    return "other";
}
}  // namespace fx::device
