#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

#include "effects/fx_memory.h"

namespace fx::device {
// PSRAM or internal RAM.
enum class MemoryKind { External, Internal };

struct MemoryRequest {
    const char* name;
    size_t bytes;
    MemoryKind kind;
};

// The delay samples, the delay positions, then one block per plate piece.
inline constexpr size_t CORE_MEMORY_BLOCKS = 2 + fx::effects::PlateReverb::MEMORY_PIECES;

// The core's buffers in a fixed order: delay-samples, delay-positions, plate-piece-0, plate-piece-1.
std::array<MemoryRequest, CORE_MEMORY_BLOCKS> coreMemoryRequests();

// Maps blocks allocated for those requests, in the same order, to the FxMemory the box takes.
fx::effects::FxMemory fxMemoryFrom(const std::array<void*, CORE_MEMORY_BLOCKS>& blocks);

enum class MemoryRegion { External, Internal, Other };

MemoryRegion regionOf(uintptr_t address);

// "external", "internal" or "other".
const char* nameOf(MemoryRegion region);
}  // namespace fx::device
