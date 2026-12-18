#pragma once
#include <cstddef>
#include <cstdint>

namespace fx::device {
// The ADS7830 command byte that reads `channel` (0 to 7): single-ended, internal reference off, converter on. The
// channel select bits are not in channel order (ADS7830 datasheet, table 2).
uint8_t ads7830CommandFor(size_t channel);
}  // namespace fx::device
