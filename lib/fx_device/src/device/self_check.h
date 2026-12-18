#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

#include "device/memory_plan.h"
#include "panel/panel_state.h"
#include "panel/vocal_fx_box.h"

namespace fx::device {
// What the box said to silence.
struct SilenceCheck {
    size_t frames;
    size_t nonzero;
    bool passed() const { return nonzero == 0; }
};

// Sets every byte of every core block to `byte`; the sizes come from coreMemoryRequests().
void fillWithByte(const std::array<void*, CORE_MEMORY_BLOCKS>& blocks, unsigned char byte);

fx::panel::PanelState allKnobsAtMaximum();

// Sets the panel to allKnobsAtMaximum() and processes `silenceMs` of silence, counting the output samples that are
// not exactly 0.0f (a NaN counts). The frame count is whole blocks of BLOCK_FRAMES (88,192 frames for 2000 ms).
SilenceCheck feedSilence(fx::panel::VocalFxBox& box, uint32_t silenceMs);
}  // namespace fx::device
