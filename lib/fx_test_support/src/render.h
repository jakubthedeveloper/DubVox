#pragma once
#include <cstddef>
#include <memory>
#include <string>

#include "audio_signal.h"
#include "scenario.h"

namespace fx::test {
// Something the listening render can play a signal through. The panel arrives once per block,
// as it does on the device.
class RenderTarget {
 public:
    virtual ~RenderTarget() = default;
    virtual void setPanel(const ScenarioPanel& panel) = 0;
    virtual void process(const float* input, float* output, size_t frames) = 0;
};

// Output equals input; ignores the panel.
class BypassTarget : public RenderTarget {
 public:
    void setPanel(const ScenarioPanel& panel) override;
    void process(const float* input, float* output, size_t frames) override;
};

// True for the names of the targets makeTarget can make. The one place that lists them.
bool isKnownTarget(const std::string& name);

// The target of a scenario's `target` name, or nothing for an unknown name.
std::unique_ptr<RenderTarget> makeTarget(const std::string& name);

struct RenderResult {
    Signal input;
    Signal output;
};

// Runs `input` through `target` in blocks of fx::audio::BLOCK_FRAMES frames, giving the target
// the panel as it is at the start of each block.
RenderResult render(const Signal& input, const Scenario& scenario, RenderTarget& target);
}  // namespace fx::test
