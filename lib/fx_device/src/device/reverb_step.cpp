#include "device/reverb_step.h"

#include <algorithm>
#include <cstdio>

#include "device/block_cycles.h"
#include "device_config.h"

namespace fx::device {
bool ReverbStep::serve(ReverbReport& report) {
    bool periodEnded = false;
    for (;;) {
        const uint32_t start = cycles_();
        if (!box_.processReverb()) return periodEnded;
        if (endBlock(cyclesBetween(start, cycles_()), report)) periodEnded = true;
    }
}

bool ReverbStep::endBlock(uint32_t cycles, ReverbReport& report) {
    blockCyclesMax_ = std::max(blockCyclesMax_, cycles);
    blocksInPeriod_ += 1;
    if (blocksInPeriod_ < diagnostics::REPORT_PERIOD_BLOCKS) return false;
    report = {box_.lateReverbBlocks(), blockCyclesMax_};
    blocksInPeriod_ = 0;
    blockCyclesMax_ = 0;
    return true;
}

size_t formatReverbLine(const ReverbReport& report, char* out, size_t capacity) {
    if (capacity == 0) return 0;
    const int length = std::snprintf(out, capacity, "reverb late=%u cycles_max=%u",
                                     static_cast<unsigned>(report.lateBlocks),
                                     static_cast<unsigned>(report.blockCyclesMax));
    if (length < 0) return 0;
    const auto written = static_cast<size_t>(length);
    return written < capacity ? written : capacity - 1;
}
}  // namespace fx::device
