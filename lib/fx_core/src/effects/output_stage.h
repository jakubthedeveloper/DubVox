#pragma once

namespace fx::effects {
// The output of the box (spec section 6, "Protection"): the repeats and the reverb summed and soft clipped, so the
// wet signal stays below OUTPUT_CEILING. The dry voice is analog and not protected here.
class OutputStage {
 public:
    float process(float repeats, float reverb) const;
};
}  // namespace fx::effects
