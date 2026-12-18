#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

#include "device/sample_format.h"

namespace fx::device {
struct CodecRegister {
    uint8_t address;
    uint8_t value;
};

inline constexpr size_t CODEC_SETTINGS_COUNT = 30;

// The ES8388 setup in write order for a sample width; each value is read back by the driver. The first write mutes the
// DAC, the last one unmutes it (0x19 = 0x22). Only the word length registers 0x0C and 0x17 depend on `bits`.
const std::array<CodecRegister, CODEC_SETTINGS_COUNT>& codecSettings(SampleBits bits);
}  // namespace fx::device
