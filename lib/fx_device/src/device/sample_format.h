#pragma once
#include <cstddef>
#include <cstdint>

namespace fx::device {
// 16-bit full scale: the magnitude of the most negative sample, which is 1.0 as a float. The largest sample is one
// less.
inline constexpr int32_t SIXTEEN_BIT_FULL_SCALE = 32768;

// The width of a codec sample. 24 takes a sign-extended 24-bit value, not the raw word of an I2S slot: with 24-bit data
// the ESP32 side also needs a frame count that is a multiple of 3 and, usually, 32-bit slots with the sample in the
// top 24 bits, so the shifting belongs to that driver code, not here.
enum class SampleBits { Sixteen = 16, TwentyFour = 24 };

// A codec sample divided by 2^(bits-1): full scale is 1.0.
float toFloat(int32_t sample, SampleBits bits);

// The nearest codec sample, halves away from zero, saturated at the ends; NaN gives 0.
int32_t toSample(float value, SampleBits bits);

// One block of 16-bit stereo frames: the samples of slot `slot` as floats.
void toFloatBlock(const int16_t* frames, size_t count, size_t slot, float* out);

// One block of floats as 16-bit stereo frames: each sample goes into both slots.
void toFramesBlock(const float* in, size_t count, int16_t* frames);
}  // namespace fx::device
