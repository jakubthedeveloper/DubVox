#pragma once
#include <cstddef>
#include <functional>

#include "audio_signal.h"
#include "panel/panel_state.h"

namespace fx::test {
// Something a signal can be played through, block by block. The panel arrives once per block,
// as it does on the device.
class RenderTarget {
 public:
    virtual ~RenderTarget() = default;
    virtual void setPanel(const fx::panel::PanelState& panel) = 0;
    // frames <= fx::audio::BLOCK_FRAMES; input and output do not overlap.
    virtual void process(const float* input, float* output, size_t frames) = 0;
};

// The panel in effect for the block that starts at `startFrame`.
using PanelForFrame = std::function<fx::panel::PanelState(size_t startFrame)>;

// The one block loop: runs `input` through `target` in blocks of fx::audio::BLOCK_FRAMES (the last
// one may be shorter), giving the target the panel before every block. The output is as long as
// the input. It starts filled with NaN, so a sample the target does not write shows up.
Signal processInBlocks(RenderTarget& target, const Signal& input, const PanelForFrame& panelAt);
Signal processInBlocks(RenderTarget& target, const Signal& input, const fx::panel::PanelState& panel);

// The same loop without allocation: `output` is sized by the caller to input.size() and is
// overwritten.
void processInBlocks(RenderTarget& target, const Signal& input, const fx::panel::PanelState& panel,
                     Signal& output);
// The block loop itself, on raw pointers: it lets a caller time a stretch of a larger buffer
// without copying it into a sub-vector. All the forms above call it. `panelAt` gets the start frame within the stretch.
void processInBlocks(RenderTarget& target, const float* input, float* output, size_t frames,
                     const PanelForFrame& panelAt);
}  // namespace fx::test
