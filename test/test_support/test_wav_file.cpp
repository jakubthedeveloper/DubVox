#include <unity.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "fx_config.h"
#include "generators.h"
#include "test_artifacts.h"
#include "wav_file.h"

using fx::audio::SAMPLE_RATE_HZ;
using fx::test::Signal;

namespace {
// Rounding to the nearest 16-bit step is off by at most half a step (1 / 32767 is one step);
// reading back as float adds one float rounding of a value up to 1.
constexpr float ROUND_TRIP_TOLERANCE = 0.5f / 32767.0f + 1e-7f;

std::string artifactPath(const std::string& name) { return fx::test::artifactsDirectory() + "/" + name; }

std::vector<uint8_t> readBytes(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

std::string textAt(const std::vector<uint8_t>& bytes, size_t offset) {
    return std::string(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                       bytes.begin() + static_cast<std::ptrdiff_t>(offset + 4));
}

uint32_t littleEndianAt(const std::vector<uint8_t>& bytes, size_t offset, size_t width) {
    uint32_t value = 0;
    for (size_t i = 0; i < width; ++i) value |= static_cast<uint32_t>(bytes[offset + i]) << (8 * i);
    return value;
}

int16_t pcmSampleAt(const std::vector<uint8_t>& bytes, size_t frame) {
    const size_t dataStart = 44;
    return static_cast<int16_t>(littleEndianAt(bytes, dataStart + 2 * frame, 2));
}

Signal halfSecondBurst() {
    const size_t frames = fx::test::framesFor(0.5f);
    return fx::test::sineBurst(frames, 440.0f, 0.8f, 0, frames, fx::test::framesFor(0.01f));
}

void testWavRoundTripKeepsEverySample() {
    const std::string path = artifactPath("wav_round_trip.wav");
    const Signal signal = halfSecondBurst();

    TEST_ASSERT_TRUE(fx::test::writeWav(path, signal));
    const auto readBack = fx::test::readWav(path);

    TEST_ASSERT_TRUE(readBack.has_value());
    TEST_ASSERT_EQUAL_size_t(signal.size(), readBack->size());
    for (size_t n = 0; n < signal.size(); ++n) {
        TEST_ASSERT_FLOAT_WITHIN(ROUND_TRIP_TOLERANCE, signal[n], (*readBack)[n]);
    }
}

void testWavHeaderIsPlainPcm16Mono() {
    const std::string path = artifactPath("wav_header.wav");
    const Signal signal = halfSecondBurst();

    TEST_ASSERT_TRUE(fx::test::writeWav(path, signal));
    const std::vector<uint8_t> bytes = readBytes(path);

    TEST_ASSERT_EQUAL_size_t(44 + 2 * signal.size(), bytes.size());
    TEST_ASSERT_EQUAL_STRING("RIFF", textAt(bytes, 0).c_str());
    TEST_ASSERT_EQUAL_UINT32(36 + 2 * signal.size(), littleEndianAt(bytes, 4, 4));
    TEST_ASSERT_EQUAL_STRING("WAVE", textAt(bytes, 8).c_str());
    TEST_ASSERT_EQUAL_STRING("fmt ", textAt(bytes, 12).c_str());
    TEST_ASSERT_EQUAL_UINT32(16, littleEndianAt(bytes, 16, 4));
    TEST_ASSERT_EQUAL_UINT32(1, littleEndianAt(bytes, 20, 2));       // PCM
    TEST_ASSERT_EQUAL_UINT32(1, littleEndianAt(bytes, 22, 2));       // channels
    TEST_ASSERT_EQUAL_UINT32(SAMPLE_RATE_HZ, littleEndianAt(bytes, 24, 4));      // sample rate
    TEST_ASSERT_EQUAL_UINT32(2 * SAMPLE_RATE_HZ, littleEndianAt(bytes, 28, 4));  // bytes per second
    TEST_ASSERT_EQUAL_UINT32(2, littleEndianAt(bytes, 32, 2));       // bytes per frame
    TEST_ASSERT_EQUAL_UINT32(16, littleEndianAt(bytes, 34, 2));      // bits per sample
    TEST_ASSERT_EQUAL_STRING("data", textAt(bytes, 36).c_str());
    TEST_ASSERT_EQUAL_UINT32(2 * signal.size(), littleEndianAt(bytes, 40, 4));
}

void testWavClampsBeyondFullScale() {
    const std::string path = artifactPath("wav_clamp.wav");

    TEST_ASSERT_TRUE(fx::test::writeWav(path, Signal{1.5f, -1.5f}));
    const std::vector<uint8_t> bytes = readBytes(path);

    TEST_ASSERT_EQUAL_size_t(48, bytes.size());
    TEST_ASSERT_EQUAL_INT16(32767, pcmSampleAt(bytes, 0));
    TEST_ASSERT_EQUAL_INT16(-32767, pcmSampleAt(bytes, 1));
}

void testReadWavOfAMissingFileIsNone() {
    const std::string path = artifactPath("wav_missing.wav");
    std::filesystem::remove(path);

    TEST_ASSERT_FALSE(fx::test::readWav(path).has_value());
}

void testReadWavOfAnotherFormatIsNone() {
    const std::string path = artifactPath("wav_not_a_wav.wav");
    {
        std::ofstream file(path, std::ios::binary);
        file << "This is a text file, long enough to fill a whole WAV header and more.";
    }

    TEST_ASSERT_FALSE(fx::test::readWav(path).has_value());
}
}  // namespace

void runWavFileTests() {
    RUN_TEST(testWavRoundTripKeepsEverySample);
    RUN_TEST(testWavHeaderIsPlainPcm16Mono);
    RUN_TEST(testWavClampsBeyondFullScale);
    RUN_TEST(testReadWavOfAMissingFileIsNone);
    RUN_TEST(testReadWavOfAnotherFormatIsNone);
}
