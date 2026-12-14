#include "render_target.h"

#include <algorithm>
#include <limits>

#include "fx_config.h"

namespace fx::test {
Signal processInBlocks(RenderTarget& target, const Signal& input, const PanelForFrame& panelAt) {
    const size_t block = static_cast<size_t>(fx::audio::BLOCK_FRAMES);
    Signal output(input.size(), std::numeric_limits<float>::quiet_NaN());
    for (size_t start = 0; start < input.size(); start += block) {
        target.setPanel(panelAt(start));
        target.process(input.data() + start, output.data() + start, std::min(block, input.size() - start));
    }
    return output;
}

Signal processInBlocks(RenderTarget& target, const Signal& input, const fx::panel::PanelState& panel) {
    return processInBlocks(target, input, [&panel](size_t) { return panel; });
}
}  // namespace fx::test
