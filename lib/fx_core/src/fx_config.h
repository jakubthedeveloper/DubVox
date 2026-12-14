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

namespace fx::delay {
// The delay time at each end of the TIME knob, on a straight line between them for now. Either may be the
// larger one: swapping them turns TIME into SPEED (long times at the minimum).
inline constexpr float TIME_AT_KNOB_MIN_MS = 50.0f;
static_assert(TIME_AT_KNOB_MIN_MS >= 10.0f && TIME_AT_KNOB_MIN_MS <= 3000.0f,
              "TIME_AT_KNOB_MIN_MS must be between 10 and 3000");
inline constexpr float TIME_AT_KNOB_MAX_MS = 1500.0f;
static_assert(TIME_AT_KNOB_MAX_MS >= 10.0f && TIME_AT_KNOB_MAX_MS <= 3000.0f,
              "TIME_AT_KNOB_MAX_MS must be between 10 and 3000");
static_assert(TIME_AT_KNOB_MIN_MS != TIME_AT_KNOB_MAX_MS, "the TIME knob must change the delay time");
}  // namespace fx::delay
