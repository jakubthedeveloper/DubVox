#include "panel/vocal_fx_box.h"

namespace fx::panel {
VocalFxBox::VocalFxBox(fx::effects::FxMemory memory) : chain_(memory) {}

void VocalFxBox::setPanel(const PanelState& panel) { panel_ = panel; }

void VocalFxBox::process(const float* voice, float* wet, size_t frames) { chain_.process(voice, wet, frames); }
}  // namespace fx::panel
