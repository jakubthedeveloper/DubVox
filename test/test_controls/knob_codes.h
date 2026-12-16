#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>

#include "fx_config.h"

// A model of a knob and of the ADS7830 reading it, shared by the controls tests.
namespace knob_model {
using fx::controls::CONTROL_SCAN_MS;
using fx::controls::KNOB_HYSTERESIS_LSB;
using fx::controls::KNOB_SMOOTHING_MS;

constexpr int TOP_CODE = 255;
constexpr size_t SCANS_PER_SECOND = static_cast<size_t>(1000.0f / CONTROL_SCAN_MS);
const size_t SCANS_IN_SMOOTHING_TIME = static_cast<size_t>(std::ceil(KNOB_SMOOTHING_MS / CONTROL_SCAN_MS));

// The position the conditioner settles at for a code held for ever: a dead zone of KNOB_HYSTERESIS_LSB codes at each
// end of the knob.
inline float settledPosition(int code) {
    float position = static_cast<float>(code - KNOB_HYSTERESIS_LSB) /
                     static_cast<float>(TOP_CODE - 2 * KNOB_HYSTERESIS_LSB);
    return std::min(1.0f, std::max(0.0f, position));
}

// The code of a knob at `position` (0..1).
inline uint8_t codeAt(double position) {
    return static_cast<uint8_t>(std::lround(TOP_CODE * position));
}

// The same code plus noise of -1, 0 or +1 LSB, clamped to the ADC range.
class NoisyReader {
 public:
    explicit NoisyReader(uint32_t seed) : engine_(seed) {}
    uint8_t read(double position) {
        int noise = static_cast<int>(engine_() % 3) - 1;
        int code = static_cast<int>(codeAt(position)) + noise;
        return static_cast<uint8_t>(std::min(TOP_CODE, std::max(0, code)));
    }

 private:
    std::mt19937 engine_;
};
}  // namespace knob_model
