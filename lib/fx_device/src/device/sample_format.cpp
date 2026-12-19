#include "device/sample_format.h"

#include <cmath>

#include "device_config.h"

namespace fx::device {
namespace {
// Every constant is exact in float: the 24-bit ends need 24 bits of mantissa, which a float has, and the reciprocal of
// a power of two is a power of two, so multiplying by it equals dividing by the scale, bit for bit.
struct Range {
    float scale;       // 2^(bits-1)
    float reciprocal;  // 1 / 2^(bits-1)
    float largest;
    float smallest;
};

constexpr Range SIXTEEN_BIT = {static_cast<float>(SIXTEEN_BIT_FULL_SCALE), 1.0f / static_cast<float>(SIXTEEN_BIT_FULL_SCALE),
                               static_cast<float>(SIXTEEN_BIT_FULL_SCALE - 1),
                               -static_cast<float>(SIXTEEN_BIT_FULL_SCALE)};
constexpr Range TWENTY_FOUR_BIT = {8388608.0f, 1.0f / 8388608.0f, 8388607.0f, -8388608.0f};
// A magnitude below this rounds to 0; at or above it, halves go away from zero.
constexpr float HALF = 0.5f;

constexpr const Range& rangeOf(SampleBits bits) { return bits == SampleBits::Sixteen ? SIXTEEN_BIT : TWENTY_FOUR_BIT; }

// always_inline: at -Os the compiler keeps sampleOf out of line, a call per sample in the block loops.
#define FX_FORMAT_INLINE [[gnu::always_inline]] inline
FX_FORMAT_INLINE float floatOf(const Range& range, int32_t sample) { return static_cast<float>(sample) * range.reciprocal; }

FX_FORMAT_INLINE int32_t nearestSample(float value) {
    if (std::fabs(value) < HALF) return 0;
    return static_cast<int32_t>(value + std::copysign(HALF, value));
}

FX_FORMAT_INLINE int32_t sampleOf(const Range& range, float value) {
    const float scaled = value * range.scale;
    if (std::isnan(scaled)) return 0;
    if (scaled >= range.largest) return static_cast<int32_t>(range.largest);
    if (scaled <= range.smallest) return static_cast<int32_t>(range.smallest);
    return nearestSample(scaled);
}
#undef FX_FORMAT_INLINE
}  // namespace

float toFloat(int32_t sample, SampleBits bits) { return floatOf(rangeOf(bits), sample); }

int32_t toSample(float value, SampleBits bits) { return sampleOf(rangeOf(bits), value); }

void toFloatBlock(const int16_t* frames, size_t count, size_t slot, float* out) {
    for (size_t frame = 0; frame < count; ++frame) {
        out[frame] = floatOf(SIXTEEN_BIT, frames[frame * audio_io::SLOTS + slot]);
    }
}

void toFramesBlock(const float* in, size_t count, int16_t* frames) {
    for (size_t frame = 0; frame < count; ++frame) {
        const auto sample = static_cast<int16_t>(sampleOf(SIXTEEN_BIT, in[frame]));
        frames[frame * audio_io::SLOTS] = sample;
        frames[frame * audio_io::SLOTS + 1] = sample;
    }
}
}  // namespace fx::device
