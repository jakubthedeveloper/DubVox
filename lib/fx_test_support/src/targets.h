#pragma once
#include <memory>
#include <string>

#include "box_memory.h"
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

// The FX core: a VocalFxBox with a tape character, on memory this target owns.
class BoxTarget : public RenderTarget {
 public:
    explicit BoxTarget(const fx::effects::TapeCharacter& character = fx::effects::TapeCharacter::configured());
    void setPanel(const fx::panel::PanelState& panel) override;
    void process(const float* input, float* output, size_t frames) override;

 private:
    // The buffers behind the memory belong here, declared before the box so they outlive it.
    BoxMemory memory_;
    fx::panel::VocalFxBox box_;
};

// True for the names of the targets makeTarget can make. The one place that lists them.
bool isKnownTarget(const std::string& name);

// The render tool's usage line; part of its message for an unknown target.
inline constexpr const char* RENDER_USAGE =
    "usage: render <scenario file> [--target <name>] [--wav <path>] [--svg <path>]";

// What `render --target <name>` reports for `name`: nothing for a target makeTarget can make; otherwise a one-line
// error naming it, then RENDER_USAGE on the next line.
std::string unknownTargetError(const std::string& name);

// The target of a scenario's `target` name, or nothing for an unknown name.
std::unique_ptr<RenderTarget> makeTarget(const std::string& name);
}  // namespace fx::test
