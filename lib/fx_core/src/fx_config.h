#pragma once

static_assert(__cplusplus >= 201703L, "The FX core needs C++17");

namespace fx::audio {
inline constexpr int SAMPLE_RATE_HZ = 44100;
static_assert(SAMPLE_RATE_HZ >= 22050 && SAMPLE_RATE_HZ <= 96000,
              "SAMPLE_RATE_HZ must be between 22050 and 96000");

// Frames per audio block. The panel controls reach the effects once per block, on the device
// and in the listening render alike.
inline constexpr int BLOCK_FRAMES = 64;
static_assert(BLOCK_FRAMES >= 16 && BLOCK_FRAMES <= 256, "BLOCK_FRAMES must be between 16 and 256");
}  // namespace fx::audio
