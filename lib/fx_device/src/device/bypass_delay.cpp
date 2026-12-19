#include "device/bypass_delay.h"

#include <algorithm>

namespace fx::device {
BypassDelay::BypassDelay(float* memory, size_t frames) : memory_(memory), frames_(frames) {
    std::fill(memory_, memory_ + frames_, 0.0f);
}

void BypassDelay::process(const float* in, float* out, size_t count, bool wet) {
    for (size_t frame = 0; frame < count; ++frame) {
        const float delayed = memory_[position_];
        memory_[position_] = in[frame];
        out[frame] = wet ? delayed : 0.0f;
        position_ = position_ + 1 == frames_ ? 0 : position_ + 1;
    }
}
}  // namespace fx::device
