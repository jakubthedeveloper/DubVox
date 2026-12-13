#pragma once

static_assert(__cplusplus >= 201703L, "The FX core needs C++17");

namespace fx::audio {
inline constexpr int SAMPLE_RATE_HZ = 44100;
static_assert(SAMPLE_RATE_HZ >= 22050 && SAMPLE_RATE_HZ <= 96000,
              "SAMPLE_RATE_HZ must be between 22050 and 96000");
}  // namespace fx::audio
