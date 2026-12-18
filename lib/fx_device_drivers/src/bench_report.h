#pragma once
#include <cstdint>

#include "device/block_cycles.h"

namespace fx::device {
// The first line of the bench report: the build, the clock the cycles are counted at and the numbers
// they are judged by, and how much of the bench task's stack was never used.
void printBenchHeader(const char* buildName, uint32_t cpuMhz, uint32_t stackFreeBytes);

// One line for a case, key=value pairs.
void printBenchCase(const char* name, const BlockCycles& cycles);

void printBenchDone();
}  // namespace fx::device
