#include "effects/output_stage.h"

#include "dsp/soft_clip.h"
#include "fx_config.h"
#include "fx_hot.h"

namespace fx::effects {
namespace {
constexpr fx::dsp::SoftClip OUTPUT_SOFT_CLIP{fx::output::OUTPUT_SOFT_CLIP_KNEE, fx::output::OUTPUT_CEILING};
}  // namespace

FX_HOT float OutputStage::process(float repeats, float reverb) {
    return OUTPUT_SOFT_CLIP.process(limiter_.process(repeats + reverb));
}
}  // namespace fx::effects
