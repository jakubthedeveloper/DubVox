#pragma once
#include <cstddef>

#include "core_memory.h"
#include "device/self_check.h"

namespace fx::device {
// Where one object that is not a core memory block landed.
struct ObjectPlacement {
    const char* name;
    size_t bytes;
    const void* address;
};

// Everything the boot report states.
struct BootReport {
    HeapSnapshot heapBefore;
    HeapSnapshot heapAfter;
    PsramSnapshot psram;
    const CoreMemory& coreMemory;
    ObjectPlacement box;
    ObjectPlacement inbox;
    SilenceCheck selfCheck;
};

// Starts the serial diagnostics at the configured speed, with a pull-up on the serial input: idle is high, and nothing
// else may hold the line when no computer is connected.
void startDiagnostics();

// Prints the heap before and the PSRAM lines, then `error memory <name>`, so the cause of a failed allocation shows.
void printMemoryError(const char* requestName, HeapSnapshot heapBefore, PsramSnapshot psram);

// Prints the boot report, one fact per line, key=value pairs.
void printBootReport(const BootReport& report);
}  // namespace fx::device
