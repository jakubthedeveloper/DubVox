#pragma once
#include <array>
#include <cstdint>

#include "fx_config.h"

namespace fx::device {
// The ADS7830 on I2C bus 0 (Wire). Used from the control task only.
class ControlBus {
 public:
    // Starts the bus. Call it from the task that will scan: the I2C interrupt is allocated on the calling core.
    bool begin();

    // Reads the eight channels once each, no averaging. False when any read failed; `codes` is then not complete.
    bool scan(std::array<uint8_t, fx::controls::ADC_CHANNELS>& codes);

 private:
    bool read(size_t channel, uint8_t& code);
};
}  // namespace fx::device
