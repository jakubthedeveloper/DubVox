#include "render_target.h"

#include <algorithm>
#include <limits>

#include "fx_config.h"

namespace fx::test {
void processInBlocks(RenderTarget& target, const float* input, float* output, size_t frames,
                     const PanelForFrame& panelAt) {
    const size_t block = static_cast<size_t>(fx::audio::BLOCK_FRAMES);
    for (size_t start = 0; start < frames; start += block) {
        target.setPanel(panelAt(start));
        target.process(input + start, output + start, std::min(block, frames - start));
    }
}

void processInBlocks(RenderTarget& target, const Signal& input, const fx::panel::PanelState& panel, Signal& output) {
    processInBlocks(target, input.data(), output.data(), input.size(), [&panel](size_t) { return panel; });
}

Signal processInBlocks(RenderTarget& target, const Signal& input, const PanelForFrame& panelAt) {
    Signal output(input.size(), std::numeric_limits<float>::quiet_NaN());
    processInBlocks(target, input.data(), output.data(), input.size(), panelAt);
    return output;
}

Signal processInBlocks(RenderTarget& target, const Signal& input, const fx::panel::PanelState& panel) {
    return processInBlocks(target, input, [&panel](size_t) { return panel; });
}
}  // namespace fx::test
