#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "device/memory_plan.h"
#include "effects/fx_memory.h"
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

// Builds the box in `box` on `memory`, runs the self check on it, then builds it again: the box that goes on to play
// starts as a new one, with every setting at zero, not with the all-knobs-at-maximum panel of the check still in its
// smoothers. The memory is left as the check left it (the constructors do not rely on it being zero).
SilenceCheck selfCheckThenRestart(std::optional<fx::panel::VocalFxBox>& box, fx::effects::FxMemory memory,
                                  uint32_t silenceMs);
}  // namespace fx::device
