#pragma once

#include "dsp/limiter.h"
#include "fx_config.h"

namespace fx::effects {
// The output of the box (spec section 6, "Protection"): the repeats and the reverb summed, turned down by a limiter
// above OUTPUT_LIMITER_THRESHOLD, then soft clipped, so what passes before the limiter's gain arrives stays below
// OUTPUT_CEILING. The dry voice is analog and not protected here.
class OutputStage {
 public:
    float process(float repeats, float reverb);

 private:
    fx::dsp::Limiter limiter_{fx::output::OUTPUT_LIMITER_THRESHOLD, fx::output::OUTPUT_LIMITER_RELEASE_MS};
};
}  // namespace fx::effects
