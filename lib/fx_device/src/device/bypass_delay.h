#pragma once
#include <cstddef>

namespace fx::device {
// A fixed delay of `frames` samples over memory handed in from outside: a sample that enters at frame n leaves at
// frame n + frames. It stands in for the FX core until the core is in the audio path.
class BypassDelay {
 public:
    // `memory` holds `frames` floats; it is cleared here.
    BypassDelay(float* memory, size_t frames);

    // With `wet` off the output is zeros and the line keeps running. `in` and `out` may be the same buffer.
    void process(const float* in, float* out, size_t count, bool wet);

 private:
    float* memory_;
    size_t frames_;
    size_t position_ = 0;
};
}  // namespace fx::device
