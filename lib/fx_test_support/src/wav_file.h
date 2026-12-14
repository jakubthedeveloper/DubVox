#pragma once
#include <optional>
#include <string>

#include "audio_signal.h"

namespace fx::test {
// 16-bit PCM mono at fx::audio::SAMPLE_RATE_HZ. Samples are clamped to -1..1.
// Returns false when the file cannot be written.
bool writeWav(const std::string& path, const Signal& signal);

// Reads 16-bit PCM mono files as written by writeWav (any sample rate, not converted).
// No value for a missing file or any other format.
std::optional<Signal> readWav(const std::string& path);

struct WavAudio {
    Signal samples;  // mono
    int sampleRateHz;
};

// Reads real-world WAV files: PCM 16 or 24 bit and 32-bit float (also inside
// WAVE_FORMAT_EXTENSIBLE), mono or stereo (mixed to mono by averaging), with any extra chunks.
// The sample rate is reported, not converted. No value for a missing file or any other format.
std::optional<WavAudio> readWavAudio(const std::string& path);
}  // namespace fx::test
