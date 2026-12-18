#include "control_bus.h"

#include <Wire.h>

#include "device/ads7830.h"
#include "device_config.h"

namespace fx::device {
bool ControlBus::begin() {
    return Wire.begin(controls_io::SDA_PIN, controls_io::SCL_PIN, controls_io::I2C_FREQUENCY_HZ);
}

bool ControlBus::read(size_t channel, uint8_t& code) {
    Wire.beginTransmission(controls_io::ADS7830_ADDRESS);
    Wire.write(ads7830CommandFor(channel));
    if (Wire.endTransmission() != 0) return false;
    if (Wire.requestFrom(controls_io::ADS7830_ADDRESS, controls_io::RESULT_BYTES) != controls_io::RESULT_BYTES) {
        return false;
    }
    code = static_cast<uint8_t>(Wire.read());
    return true;
}

bool ControlBus::scan(std::array<uint8_t, fx::controls::ADC_CHANNELS>& codes) {
    for (size_t channel = 0; channel < codes.size(); ++channel) {
        if (!read(channel, codes[channel])) return false;
    }
    return true;
}
}  // namespace fx::device
