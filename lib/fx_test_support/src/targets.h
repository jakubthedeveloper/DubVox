#pragma once
#include <memory>
#include <string>

#include "effects/fx_memory.h"
#include "panel/vocal_fx_box.h"
#include "render_target.h"
#include "target_names.h"

namespace fx::test {
// Output equals input; ignores the panel.
class BypassTarget : public RenderTarget {
 public:
    void setPanel(const fx::panel::PanelState& panel) override;
    void process(const float* input, float* output, size_t frames) override;
};

// The FX core: a VocalFxBox on memory this target owns.
class BoxTarget : public RenderTarget {
 public:
    BoxTarget();
    void setPanel(const fx::panel::PanelState& panel) override;
    void process(const float* input, float* output, size_t frames) override;

 private:
    // The buffers behind the memory belong here, declared before the box so they outlive it.
    fx::effects::FxMemory memory_;
    fx::panel::VocalFxBox box_;
};

// True for the names of the targets makeTarget can make. The one place that lists them.
bool isKnownTarget(const std::string& name);

// The target of a scenario's `target` name, or nothing for an unknown name.
std::unique_ptr<RenderTarget> makeTarget(const std::string& name);
}  // namespace fx::test
