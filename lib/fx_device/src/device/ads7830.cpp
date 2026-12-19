#include "device/ads7830.h"

namespace fx::device {
namespace {
// Single-ended input, internal reference off, converter on; the channel select goes in bits 6 to 4.
constexpr uint8_t SINGLE_ENDED_CONVERTER_ON = 0x84;
constexpr unsigned SELECT_SHIFT = 4;
constexpr unsigned SELECT_MASK = 0x07;
}  // namespace

uint8_t ads7830CommandFor(size_t channel) {
    const unsigned select = ((channel << 2) | (channel >> 1)) & SELECT_MASK;
    return static_cast<uint8_t>(SINGLE_ENDED_CONVERTER_ON | (select << SELECT_SHIFT));
}
}  // namespace fx::device
