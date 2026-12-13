#include "audio_signal.h"

#include <algorithm>
#include <cmath>

namespace fx::test {
size_t framesFor(float seconds) {
    const double frames = std::round(static_cast<double>(seconds) * SAMPLE_RATE_HZ_DOUBLE);
    return frames > 0.0 ? static_cast<size_t>(frames) : 0;
}

Signal slice(const Signal& signal, size_t start, size_t frames) {
    if (start >= signal.size()) return {};
    const size_t end = start + std::min(frames, signal.size() - start);
    return Signal(signal.begin() + static_cast<std::ptrdiff_t>(start),
                  signal.begin() + static_cast<std::ptrdiff_t>(end));
}
}  // namespace fx::test
