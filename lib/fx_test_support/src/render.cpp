#include "render.h"

#include <utility>

#include "fx_config.h"

namespace fx::test {
namespace {
float secondsAtFrame(size_t frame) { return static_cast<float>(frame) / static_cast<float>(fx::audio::SAMPLE_RATE_HZ); }
}  // namespace

RenderResult render(const Signal& input, const Scenario& scenario, RenderTarget& target) {
    Signal output = processInBlocks(target, input, [&scenario](size_t startFrame) {
        return panelAt(scenario, secondsAtFrame(startFrame));
    });
    return {input, std::move(output)};
}
}  // namespace fx::test
