#include "wav_file.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <vector>

#include "fx_config.h"

namespace fx::test {
namespace {
// Canonical 44-byte RIFF/WAVE header of 16-bit PCM (Microsoft "Multimedia Programming Interface
// and Data Specifications 1.0", 1991).
constexpr size_t HEADER_BYTES = 44;
constexpr uint32_t FMT_CHUNK_BYTES = 16;
constexpr uint16_t FORMAT_PCM = 1;
constexpr uint16_t CHANNELS = 1;
constexpr uint16_t BITS_PER_SAMPLE = 16;
constexpr uint16_t BYTES_PER_FRAME = CHANNELS * BITS_PER_SAMPLE / 8;
constexpr double PCM16_FULL_SCALE = 32767.0;

using Bytes = std::vector<uint8_t>;

void appendText(Bytes& bytes, const char (&text)[5]) { bytes.insert(bytes.end(), text, text + 4); }

void appendLittleEndian(Bytes& bytes, uint32_t value, size_t width) {
    for (size_t i = 0; i < width; ++i) bytes.push_back(static_cast<uint8_t>(value >> (8 * i)));
}

bool hasTextAt(const Bytes& bytes, size_t offset, const char (&text)[5]) {
    return std::equal(text, text + 4, bytes.begin() + static_cast<std::ptrdiff_t>(offset));
}

uint32_t littleEndianAt(const Bytes& bytes, size_t offset, size_t width) {
    uint32_t value = 0;
    for (size_t i = 0; i < width; ++i) value |= static_cast<uint32_t>(bytes[offset + i]) << (8 * i);
    return value;
}

int16_t toPcm16(float sample) {
    const double clamped = std::isnan(sample) ? 0.0 : std::clamp(static_cast<double>(sample), -1.0, 1.0);
    return static_cast<int16_t>(std::lround(clamped * PCM16_FULL_SCALE));
}

Bytes headerFor(size_t frames) {
    const uint32_t dataBytes = static_cast<uint32_t>(frames * BYTES_PER_FRAME);
    const uint32_t sampleRate = static_cast<uint32_t>(fx::audio::SAMPLE_RATE_HZ);
    Bytes header;
    appendText(header, "RIFF");
    appendLittleEndian(header, static_cast<uint32_t>(HEADER_BYTES) - 8 + dataBytes, 4);
    appendText(header, "WAVE");
    appendText(header, "fmt ");
    appendLittleEndian(header, FMT_CHUNK_BYTES, 4);
    appendLittleEndian(header, FORMAT_PCM, 2);
    appendLittleEndian(header, CHANNELS, 2);
    appendLittleEndian(header, sampleRate, 4);
    appendLittleEndian(header, sampleRate * BYTES_PER_FRAME, 4);
    appendLittleEndian(header, BYTES_PER_FRAME, 2);
    appendLittleEndian(header, BITS_PER_SAMPLE, 2);
    appendText(header, "data");
    appendLittleEndian(header, dataBytes, 4);
    return header;
}

bool isOurFormat(const Bytes& bytes) {
    return bytes.size() >= HEADER_BYTES && hasTextAt(bytes, 0, "RIFF") && hasTextAt(bytes, 8, "WAVE") &&
           hasTextAt(bytes, 12, "fmt ") && littleEndianAt(bytes, 16, 4) == FMT_CHUNK_BYTES &&
           littleEndianAt(bytes, 20, 2) == FORMAT_PCM && littleEndianAt(bytes, 22, 2) == CHANNELS &&
           littleEndianAt(bytes, 32, 2) == BYTES_PER_FRAME && littleEndianAt(bytes, 34, 2) == BITS_PER_SAMPLE &&
           hasTextAt(bytes, 36, "data") && littleEndianAt(bytes, 40, 4) % BYTES_PER_FRAME == 0 &&
           littleEndianAt(bytes, 40, 4) <= bytes.size() - HEADER_BYTES;
}
}  // namespace

bool writeWav(const std::string& path, const Signal& signal) {
    Bytes bytes = headerFor(signal.size());
    for (float sample : signal) {
        appendLittleEndian(bytes, static_cast<uint16_t>(toPcm16(sample)), BYTES_PER_FRAME);
    }
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return static_cast<bool>(file);
}

std::optional<Signal> readWav(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::nullopt;
    const Bytes bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (!isOurFormat(bytes)) return std::nullopt;
    Signal signal(littleEndianAt(bytes, 40, 4) / BYTES_PER_FRAME);
    for (size_t n = 0; n < signal.size(); ++n) {
        const auto pcm = static_cast<int16_t>(littleEndianAt(bytes, HEADER_BYTES + n * BYTES_PER_FRAME, 2));
        signal[n] = static_cast<float>(pcm / PCM16_FULL_SCALE);
    }
    return signal;
}
}  // namespace fx::test
