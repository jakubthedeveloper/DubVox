#include "panel/dub_vox_box.h"

#include "fx_hot.h"
#include "panel/panel_voicing.h"

namespace fx::panel {
DubVoxBox::DubVoxBox(fx::effects::FxMemory memory, const fx::effects::TapeCharacter& character)
    : chain_(memory, character) {}

FX_HOT void DubVoxBox::setPanel(const PanelState& panel) { panel_ = panel; }

FX_HOT void DubVoxBox::processAudio(const float* voice, float* wet, size_t frames) {
    chain_.apply(parametersFor(panel_));
    chain_.processAudio(voice, wet, frames);
    clipMeter_.observe(voice, frames);
}

FX_HOT bool DubVoxBox::processReverb() { return chain_.processReverb(); }

FX_HOT void DubVoxBox::process(const float* voice, float* wet, size_t frames) {
    processAudio(voice, wet, frames);
    processReverb();
}

FX_HOT bool DubVoxBox::clipIndicator() const { return clipMeter_.isLit(); }
}  // namespace fx::panel
