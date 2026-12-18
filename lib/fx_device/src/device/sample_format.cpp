#include "device/sample_format.h"

#include <cmath>

namespace fx::device {
namespace {
// Every constant is exact in float: the 24-bit ends need 24 bits of mantissa, which a float has.
struct Range {
    float scale;  // 2^(bits-1)
    float largest;
    float smallest;
};

constexpr Range SIXTEEN_BIT = {32768.0f, 32767.0f, -32768.0f};
constexpr Range TWENTY_FOUR_BIT = {8388608.0f, 8388607.0f, -8388608.0f};
// A magnitude below this rounds to 0; at or above it, halves go away from zero.
constexpr float HALF = 0.5f;

constexpr Range rangeOf(SampleBits bits) { return bits == SampleBits::Sixteen ? SIXTEEN_BIT : TWENTY_FOUR_BIT; }

int32_t nearestSample(float value) {
    if (std::fabs(value) < HALF) return 0;
    return static_cast<int32_t>(value + std::copysign(HALF, value));
}
}  // namespace

float toFloat(int32_t sample, SampleBits bits) { return static_cast<float>(sample) / rangeOf(bits).scale; }

int32_t toSample(float value, SampleBits bits) {
    const Range range = rangeOf(bits);
    const float scaled = value * range.scale;
    if (std::isnan(scaled)) return 0;
    if (scaled >= range.largest) return static_cast<int32_t>(range.largest);
    if (scaled <= range.smallest) return static_cast<int32_t>(range.smallest);
    return nearestSample(scaled);
}

void toFloatBlock(const int16_t* frames, size_t count, size_t slot, float* out) {
    constexpr size_t SLOTS = 2;
    for (size_t frame = 0; frame < count; ++frame) {
        out[frame] = toFloat(frames[frame * SLOTS + slot], SampleBits::Sixteen);
    }
}

void toFramesBlock(const float* in, size_t count, int16_t* frames) {
    constexpr size_t SLOTS = 2;
    for (size_t frame = 0; frame < count; ++frame) {
        const auto sample = static_cast<int16_t>(toSample(in[frame], SampleBits::Sixteen));
        frames[frame * SLOTS] = sample;
        frames[frame * SLOTS + 1] = sample;
    }
}
}  // namespace fx::device
