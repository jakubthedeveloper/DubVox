#include <unity.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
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


// A WAV file built byte by byte, so the tests do not depend on writeWav.
using Bytes = std::vector<uint8_t>;

constexpr uint16_t FORMAT_PCM = 1;
constexpr uint16_t FORMAT_FLOAT = 3;
constexpr uint16_t FORMAT_EXTENSIBLE = 0xFFFE;
constexpr uint32_t EXTENSIBLE_FMT_BYTES = 40;
constexpr uint16_t EXTENSIBLE_EXTRA_BYTES = 22;
// The 14 bytes of the sub-format GUID after its first two bytes (the format code).
constexpr uint8_t GUID_TAIL[14] = {0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71};

void put(Bytes& bytes, uint32_t value, size_t width) {
    for (size_t i = 0; i < width; ++i) bytes.push_back(static_cast<uint8_t>(value >> (8 * i)));
}

void putText(Bytes& bytes, const std::string& text) { bytes.insert(bytes.end(), text.begin(), text.end()); }

Bytes chunk(const std::string& id, const Bytes& data) {
    Bytes bytes;
    putText(bytes, id);
    put(bytes, static_cast<uint32_t>(data.size()), 4);
    bytes.insert(bytes.end(), data.begin(), data.end());
    if (data.size() % 2 == 1) bytes.push_back(0);
    return bytes;
}

struct Format {
    uint16_t code = FORMAT_PCM;
    uint16_t channels = 1;
    uint32_t sampleRate = 44100;
    uint16_t bits = 16;
    bool extensible = false;
};

Bytes fmtChunk(const Format& format) {
    const uint16_t blockAlign = static_cast<uint16_t>(format.channels * format.bits / 8);
    Bytes data;
    put(data, format.extensible ? FORMAT_EXTENSIBLE : format.code, 2);
    put(data, format.channels, 2);
    put(data, format.sampleRate, 4);
    put(data, format.sampleRate * blockAlign, 4);
    put(data, blockAlign, 2);
    put(data, format.bits, 2);
    if (format.extensible) {
        put(data, EXTENSIBLE_EXTRA_BYTES, 2);
        put(data, format.bits, 2);  // valid bits
        put(data, 0, 4);            // channel mask
        put(data, format.code, 2);  // sub-format
        data.insert(data.end(), GUID_TAIL, GUID_TAIL + sizeof(GUID_TAIL));
    }
    return chunk("fmt ", data);
}

std::string writeFile(const std::string& name, const std::vector<Bytes>& chunks) {
    Bytes body;
    putText(body, "WAVE");
    for (const Bytes& c : chunks) body.insert(body.end(), c.begin(), c.end());
    Bytes file;
    putText(file, "RIFF");
    put(file, static_cast<uint32_t>(body.size()), 4);
    file.insert(file.end(), body.begin(), body.end());
    const std::string path = artifactPath(name);
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    return path;
}

Bytes pcm24Frames(const std::vector<int32_t>& values) {
    Bytes data;
    for (int32_t value : values) put(data, static_cast<uint32_t>(value) & 0xFFFFFFu, 3);
    return data;
}

Bytes float32Frames(const std::vector<float>& values) {
    Bytes data;
    for (float value : values) {
        uint32_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        put(data, bits, 4);
    }
    return data;
}

Bytes pcm16Frames(const std::vector<int16_t>& values) {
    Bytes data;
    for (int16_t value : values) put(data, static_cast<uint16_t>(value), 2);
    return data;
}

// writeWav scales by 32767 and rounds; readWavAudio divides the integer by 32768. The result is
// exact up to the float rounding of that division.
constexpr float EXACT_TOLERANCE = 1e-7f;

void testReadWavAudioReadsWhatWriteWavWrote() {
    const std::string path = artifactPath("wav_audio_round_trip.wav");
    const Signal signal = halfSecondBurst();
    TEST_ASSERT_TRUE(fx::test::writeWav(path, signal));

    const auto audio = fx::test::readWavAudio(path);

    TEST_ASSERT_TRUE(audio.has_value());
    TEST_ASSERT_EQUAL_INT(SAMPLE_RATE_HZ, audio->sampleRateHz);
    TEST_ASSERT_EQUAL_size_t(signal.size(), audio->samples.size());
    for (size_t n = 0; n < signal.size(); ++n) {
        const float expected = static_cast<float>(std::lround(static_cast<double>(signal[n]) * 32767.0) / 32768.0);
        TEST_ASSERT_FLOAT_WITHIN(EXACT_TOLERANCE, expected, audio->samples[n]);
    }
}

void testReadWavAudioMixesStereo24BitToTheAverage() {
    const int32_t full = 8388607;
    const std::vector<int32_t> frames = {full, -full, 4194304, 0, 1000, -3000};  // L R, L R, L R
    Format format;
    format.channels = 2;
    format.bits = 24;
    const std::string path = writeFile("wav_stereo24.wav", {fmtChunk(format), chunk("data", pcm24Frames(frames))});

    const auto audio = fx::test::readWavAudio(path);

    TEST_ASSERT_TRUE(audio.has_value());
    TEST_ASSERT_EQUAL_size_t(3, audio->samples.size());
    const float tolerance = 1.0f / 8388608.0f + 1e-7f;  // one 24-bit step plus float rounding
    TEST_ASSERT_FLOAT_WITHIN(tolerance, 0.0f, audio->samples[0]);
    TEST_ASSERT_TRUE(audio->samples[1] == 0.25f);  // exactly 4194304 / 8388608
    TEST_ASSERT_FLOAT_WITHIN(tolerance, -1000.0f / 8388608.0f, audio->samples[2]);
}

const std::vector<float> FLOAT_VALUES = {0.0f, 0.5f, -0.25f, 1.5f, -0.123456789f};

Format floatFormat(bool extensible) {
    Format format;
    format.code = FORMAT_FLOAT;
    format.bits = 32;
    format.extensible = extensible;
    return format;
}

void testReadWavAudioReadsFloat32Exactly() {
    const std::string path = writeFile("wav_float.wav", {fmtChunk(floatFormat(false)), chunk("data", float32Frames(FLOAT_VALUES))});

    const auto audio = fx::test::readWavAudio(path);

    TEST_ASSERT_TRUE(audio.has_value());
    TEST_ASSERT_TRUE(FLOAT_VALUES == audio->samples);
}

void testReadWavAudioReadsExtensibleFloat32LikePlainFloat32() {
    const std::string path = writeFile("wav_float_ext.wav", {fmtChunk(floatFormat(true)), chunk("data", float32Frames(FLOAT_VALUES))});

    const auto audio = fx::test::readWavAudio(path);

    TEST_ASSERT_TRUE(audio.has_value());
    TEST_ASSERT_TRUE(FLOAT_VALUES == audio->samples);
}

void testReadWavAudioSkipsAnOddSizedChunkBeforeTheData() {
    const Bytes odd = {'a', 'b', 'c'};
    const std::vector<int16_t> values = {1000, -2000, 3000};
    const std::string path = writeFile("wav_odd_chunk.wav", {fmtChunk(Format{}), chunk("LIST", odd),
                                                              chunk("data", pcm16Frames(values)),
                                                              chunk("LIST", odd)});

    const auto audio = fx::test::readWavAudio(path);

    TEST_ASSERT_TRUE(audio.has_value());
    TEST_ASSERT_EQUAL_size_t(values.size(), audio->samples.size());
    for (size_t n = 0; n < values.size(); ++n) {
        TEST_ASSERT_FLOAT_WITHIN(1e-7f, static_cast<float>(values[n]) / 32768.0f, audio->samples[n]);
    }
}

void testReadWavAudioReportsTheFileSampleRate() {
    Format format;
    format.sampleRate = 22050;
    const std::string path = writeFile("wav_22k.wav", {fmtChunk(format), chunk("data", pcm16Frames({1, 2}))});

    const auto audio = fx::test::readWavAudio(path);

    TEST_ASSERT_TRUE(audio.has_value());
    TEST_ASSERT_EQUAL_INT(22050, audio->sampleRateHz);
}

void assertRefused(const std::string& path) { TEST_ASSERT_FALSE(fx::test::readWavAudio(path).has_value()); }

void testReadWavAudioRefusesAMissingFile() { assertRefused(artifactPath("wav_audio_missing.wav")); }

void testReadWavAudioRefusesAFileThatIsNotRiffWave() {
    const std::string path = artifactPath("wav_audio_not_riff.wav");
    std::ofstream(path) << "this is not a wave file at all, just text";
    assertRefused(path);
}

void testReadWavAudioRefuses8BitPcm() {
    Format format;
    format.bits = 8;
    assertRefused(writeFile("wav_8bit.wav", {fmtChunk(format), chunk("data", Bytes{1, 2})}));
}

void testReadWavAudioRefusesThreeChannels() {
    Format format;
    format.channels = 3;
    assertRefused(writeFile("wav_3ch.wav", {fmtChunk(format), chunk("data", pcm16Frames({1, 2, 3}))}));
}

void testReadWavAudioRefusesAFileWithoutDataChunk() { assertRefused(writeFile("wav_no_data.wav", {fmtChunk(Format{})})); }

void testReadWavAudioRefusesAFileWithoutFmtChunk() {
    assertRefused(writeFile("wav_no_fmt.wav", {chunk("data", pcm16Frames({1, 2}))}));
}

void testReadWavAudioRefusesABlockAlignThatDoesNotMatchTheFormat() {
    Bytes fmt = fmtChunk(Format{});
    fmt[8 + 12] = 4;  // block align of 16-bit mono is 2; the fmt data starts after the 8-byte chunk header
    assertRefused(writeFile("wav_bad_align.wav", {fmt, chunk("data", pcm16Frames({1, 2}))}));
}

void testReadWavAudioRefusesAnExtensibleFormatWithAnotherGuid() {
    Bytes fmt = fmtChunk(floatFormat(true));
    fmt[8 + 24 + 2] = 0x55;  // first byte of the GUID after the two-byte format code
    assertRefused(writeFile("wav_bad_guid.wav", {fmt, chunk("data", float32Frames(FLOAT_VALUES))}));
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
    RUN_TEST(testReadWavAudioReadsWhatWriteWavWrote);
    RUN_TEST(testReadWavAudioMixesStereo24BitToTheAverage);
    RUN_TEST(testReadWavAudioReadsFloat32Exactly);
    RUN_TEST(testReadWavAudioReadsExtensibleFloat32LikePlainFloat32);
    RUN_TEST(testReadWavAudioSkipsAnOddSizedChunkBeforeTheData);
    RUN_TEST(testReadWavAudioReportsTheFileSampleRate);
    RUN_TEST(testReadWavAudioRefusesAMissingFile);
    RUN_TEST(testReadWavAudioRefusesAFileThatIsNotRiffWave);
    RUN_TEST(testReadWavAudioRefuses8BitPcm);
    RUN_TEST(testReadWavAudioRefusesThreeChannels);
    RUN_TEST(testReadWavAudioRefusesAFileWithoutDataChunk);
    RUN_TEST(testReadWavAudioRefusesAFileWithoutFmtChunk);
    RUN_TEST(testReadWavAudioRefusesABlockAlignThatDoesNotMatchTheFormat);
    RUN_TEST(testReadWavAudioRefusesAnExtensibleFormatWithAnotherGuid);
}
