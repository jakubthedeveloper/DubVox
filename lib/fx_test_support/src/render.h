#pragma once
#include "audio_signal.h"
#include "render_target.h"
#include "scenario.h"

namespace fx::test {
struct RenderResult {
    Signal input;
    Signal output;
};

// Runs `input` through `target` in blocks, giving the target the scenario's panel as it is at the
// start of each block.
RenderResult render(const Signal& input, const Scenario& scenario, RenderTarget& target);
}  // namespace fx::test
