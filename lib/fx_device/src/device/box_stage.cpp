#include "device/box_stage.h"

#include <algorithm>

namespace fx::device {
void BoxStage::process(const float* in, float* out, size_t frames) {
    box_.setPanel(inbox_.latest());
    box_.processAudio(in, out, frames);
    reverb_.wake();
    if (box_.clipIndicator()) inbox_.reportClip();
    if (!output_.load(std::memory_order_relaxed)) std::fill(out, out + frames, 0.0f);
}
}  // namespace fx::device
