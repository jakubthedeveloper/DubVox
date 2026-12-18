#include "panel/vocal_fx_box.h"

#include "panel/panel_voicing.h"

namespace fx::panel {
VocalFxBox::VocalFxBox(fx::effects::FxMemory memory, const fx::effects::TapeCharacter& character)
    : chain_(memory, character) {}

void VocalFxBox::setPanel(const PanelState& panel) { panel_ = panel; }

void VocalFxBox::process(const float* voice, float* wet, size_t frames) {
    chain_.apply(parametersFor(panel_));
    chain_.process(voice, wet, frames);
    clipMeter_.observe(voice, frames);
}

bool VocalFxBox::clipIndicator() const { return clipMeter_.isLit(); }
}  // namespace fx::panel
