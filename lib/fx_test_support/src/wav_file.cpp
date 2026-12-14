#include "wav_file.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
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

// --- General reader: chunk by chunk ---
constexpr size_t RIFF_HEADER_BYTES = 12;
constexpr size_t CHUNK_HEADER_BYTES = 8;
constexpr uint16_t FORMAT_FLOAT = 3;
constexpr uint16_t FORMAT_EXTENSIBLE = 0xFFFE;
// WAVE_FORMAT_EXTENSIBLE: fmt data is 18 bytes of the plain header plus the extension size,
// valid bits, channel mask, and a sub-format GUID whose first two bytes are the format code.
constexpr size_t FMT_BASE_BYTES = 16;
constexpr size_t FMT_EXTENSIBLE_BYTES = 40;
constexpr size_t FMT_SUBFORMAT_OFFSET = 24;
// The 14 bytes of the standard sub-format GUID that follow its two-byte format code.
constexpr size_t FMT_GUID_TAIL_OFFSET = FMT_SUBFORMAT_OFFSET + 2;
constexpr std::array<uint8_t, 14> STANDARD_GUID_TAIL = {0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80,
                                                         0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71};
constexpr size_t FMT_BLOCK_ALIGN_OFFSET = 12;
constexpr uint16_t BITS_24 = 24;
constexpr uint16_t BITS_FLOAT32 = 32;
constexpr double PCM16_SCALE = 32768.0;
constexpr double PCM24_SCALE = 8388608.0;
constexpr uint16_t MAX_CHANNELS = 2;

enum class SampleKind { Pcm16, Pcm24, Float32 };

struct Chunk {
    size_t dataOffset;
    size_t dataBytes;
};

struct AudioFormat {
    SampleKind kind;
    uint16_t channels;
    uint32_t sampleRateHz;
};

// The chunk starting at `offset`, cut short when the file ends inside it; none at the end of file.
std::optional<Chunk> chunkAt(const Bytes& bytes, size_t offset) {
    if (offset + CHUNK_HEADER_BYTES > bytes.size()) return std::nullopt;
    const size_t declared = littleEndianAt(bytes, offset + 4, 4);
    const size_t dataOffset = offset + CHUNK_HEADER_BYTES;
    return Chunk{dataOffset, std::min(declared, bytes.size() - dataOffset)};
}

size_t nextChunkOffset(const Chunk& chunk) { return chunk.dataOffset + chunk.dataBytes + chunk.dataBytes % 2; }

std::optional<Chunk> findChunk(const Bytes& bytes, const char (&id)[5]) {
    for (size_t offset = RIFF_HEADER_BYTES; auto chunk = chunkAt(bytes, offset); offset = nextChunkOffset(*chunk)) {
        if (hasTextAt(bytes, offset, id)) return chunk;
    }
    return std::nullopt;
}

std::optional<SampleKind> sampleKindOf(uint16_t formatCode, uint16_t bits) {
    if (formatCode == FORMAT_PCM && bits == BITS_PER_SAMPLE) return SampleKind::Pcm16;
    if (formatCode == FORMAT_PCM && bits == BITS_24) return SampleKind::Pcm24;
    if (formatCode == FORMAT_FLOAT && bits == BITS_FLOAT32) return SampleKind::Float32;
    return std::nullopt;
}

size_t bytesPerSample(SampleKind kind) {
    switch (kind) {
        case SampleKind::Pcm16: return 2;
        case SampleKind::Pcm24: return 3;
        case SampleKind::Float32: return 4;
    }
    return 0;
}

std::optional<AudioFormat> parseFormat(const Bytes& bytes, const Chunk& fmt) {
    if (fmt.dataBytes < FMT_BASE_BYTES) return std::nullopt;
    uint16_t formatCode = static_cast<uint16_t>(littleEndianAt(bytes, fmt.dataOffset, 2));
    if (formatCode == FORMAT_EXTENSIBLE) {
        if (fmt.dataBytes < FMT_EXTENSIBLE_BYTES) return std::nullopt;
        formatCode = static_cast<uint16_t>(littleEndianAt(bytes, fmt.dataOffset + FMT_SUBFORMAT_OFFSET, 2));
        const auto tail = bytes.begin() + static_cast<std::ptrdiff_t>(fmt.dataOffset + FMT_GUID_TAIL_OFFSET);
        if (!std::equal(STANDARD_GUID_TAIL.begin(), STANDARD_GUID_TAIL.end(), tail)) return std::nullopt;
    }
    const uint16_t channels = static_cast<uint16_t>(littleEndianAt(bytes, fmt.dataOffset + 2, 2));
    const uint16_t bits = static_cast<uint16_t>(littleEndianAt(bytes, fmt.dataOffset + 14, 2));
    const auto kind = sampleKindOf(formatCode, bits);
    if (!kind || channels < 1 || channels > MAX_CHANNELS) return std::nullopt;
    const uint16_t blockAlign = static_cast<uint16_t>(littleEndianAt(bytes, fmt.dataOffset + FMT_BLOCK_ALIGN_OFFSET, 2));
    if (blockAlign != channels * bytesPerSample(*kind)) return std::nullopt;
    return AudioFormat{*kind, channels, littleEndianAt(bytes, fmt.dataOffset + 4, 4)};
}

double sampleAt(const Bytes& bytes, size_t offset, SampleKind kind) {
    const uint32_t raw = littleEndianAt(bytes, offset, bytesPerSample(kind));
    switch (kind) {
        case SampleKind::Pcm16: return static_cast<int16_t>(raw) / PCM16_SCALE;
        case SampleKind::Pcm24: {
            const int32_t signedValue = static_cast<int32_t>(raw << 8) >> 8;
            return signedValue / PCM24_SCALE;
        }
        case SampleKind::Float32: {
            float value;
            std::memcpy(&value, &raw, sizeof(value));
            return static_cast<double>(value);
        }
    }
    return 0.0;
}

Signal mixToMono(const Bytes& bytes, const Chunk& data, const AudioFormat& format) {
    const size_t sampleBytes = bytesPerSample(format.kind);
    const size_t frameBytes = sampleBytes * format.channels;
    Signal mono(data.dataBytes / frameBytes);
    for (size_t frame = 0; frame < mono.size(); ++frame) {
        double sum = 0.0;
        for (size_t channel = 0; channel < format.channels; ++channel) {
            sum += sampleAt(bytes, data.dataOffset + frame * frameBytes + channel * sampleBytes, format.kind);
        }
        mono[frame] = static_cast<float>(sum / format.channels);
    }
    return mono;
}

bool isRiffWave(const Bytes& bytes) {
    return bytes.size() >= RIFF_HEADER_BYTES && hasTextAt(bytes, 0, "RIFF") && hasTextAt(bytes, 8, "WAVE");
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

std::optional<WavAudio> readWavAudio(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::nullopt;
    const Bytes bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (!isRiffWave(bytes)) return std::nullopt;
    const auto fmt = findChunk(bytes, "fmt ");
    const auto data = findChunk(bytes, "data");
    if (!fmt || !data) return std::nullopt;
    const auto format = parseFormat(bytes, *fmt);
    if (!format) return std::nullopt;
    return WavAudio{mixToMono(bytes, *data, *format), static_cast<int>(format->sampleRateHz)};
}
}  // namespace fx::test
