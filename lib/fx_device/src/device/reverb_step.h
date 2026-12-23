#pragma once
#include <cstddef>
#include <cstdint>

#include "device/audio_block.h"
#include "panel/dub_vox_box.h"

namespace fx::device {
// What the reverb core tells the console once per report period.
struct ReverbReport {
    uint32_t lateBlocks = 0;      // reverb blocks that were not ready in time, since boot
    uint32_t blockCyclesMax = 0;  // the longest reverb block of the period
};

// The reverb core's work, without the task: serve() is called on every wake.
class ReverbStep {
 public:
    ReverbStep(fx::panel::DubVoxBox& box, CycleCounter cycles) : box_(box), cycles_(cycles) {}

    // Runs every waiting block of the reverb. True when a report period ended, with its report in `report`.
    bool serve(ReverbReport& report);

 private:
    bool endBlock(uint32_t cycles, ReverbReport& report);

    fx::panel::DubVoxBox& box_;
    CycleCounter cycles_;
    uint32_t blocksInPeriod_ = 0;
    uint32_t blockCyclesMax_ = 0;
};

// `reverb late=... cycles_max=...`, without the newline, into the caller's buffer. Returns the length written; the
// text is cut to fit `capacity`.
size_t formatReverbLine(const ReverbReport& report, char* out, size_t capacity);
}  // namespace fx::device
